// Domain: cards-store
#include "services/card_service.hpp"

#include <algorithm>
#include <array>
#include <span>
#include <stdexcept>
#include <string_view>
#include <utility>

#include "cards/card_group_key.hpp"
#include "cards/changed_card_columns.hpp"
#include "cards/pg_card_repository.hpp"
#include "cards/pg_card_revision_repository.hpp"
#include "cards/pg_card_store_lock.hpp"
#include "embedding/pg_vector_store.hpp"
#include "pg/values.hpp"
#include "services/card_promotion_rejected_error.hpp"

namespace gn::services {
namespace {

using domain::CloneCard;

//PATCH で変わったときに改訂を残す列
constexpr std::array<std::string_view, 4> REVISION_TRACKED_COLUMNS{ "domain", "visibility", "category", "retired_at" };

std::string group_key_of(const cards::CardListFilters& filters) {
	const auto flag = [](bool value) { return std::string(value ? "true" : "false"); };
	return cards::card_group_key({
		{ "domain", filters.domain },
		{ "visibility", filters.visibility },
		{ "category", filters.category },
		{ "tag", filters.tag },
		{ "q", filters.query },
		{ "includeSuperseded", flag(filters.include_superseded) },
		{ "includeRetired", flag(filters.include_retired) },
		{ "includeDiscarded", flag(filters.include_discarded) },
		{ "limit", std::to_string(filters.limit) },
		{ "offset", std::to_string(filters.offset) },
		{ "sort", filters.sort },
		{ "order", filters.order },
	});
}

}

CardService::CardService(CardServiceOptions options)
	: pool_(options.pool),
	  embedder_(options.embedder),
	  public_card_gate_(options.public_card_gate),
	  id_factory_(options.id_factory ? std::move(options.id_factory) : ids::IdFactory(ids::ulid)),
	  clock_(options.clock ? std::move(options.clock) : clock::Clock(clock::now_ms)),
	  groups_(options.group_cache) {}

std::vector<CloneCard> CardService::list(const cards::CardListFilters& filters) {
	const std::string key = group_key_of(filters);
	pg::Session session(pool_);
	cards::PgCardRepository repository(session);
	const std::string version = repository.write_version();
	{
		const std::lock_guard lock(groups_mutex_);
		if (auto cached = groups_.get(key, version)) return std::move(*cached);
	}
	auto found = repository.list(filters);
	//読む間に別の接続が書いていれば found は version より新しい。次の参照は新しい版で来て捨てるので、古い一覧が残ることは無い
	const std::lock_guard lock(groups_mutex_);
	groups_.remember(key, version, found);
	return found;
}

std::optional<CloneCard> CardService::get(const std::string& id) {
	pg::Session session(pool_);
	return cards::PgCardRepository(session).get_by_id(id);
}

std::optional<cards::SupersedeChain> CardService::supersede_chain(const std::string& id) {
	pg::Session session(pool_);
	cards::PgCardRepository repository(session);
	return cards::resolve_supersede_chain(
		{
			.get_by_id = [&](const std::string& card_id) { return repository.get_by_id(card_id); },
			.list_superseded_by_card_id = [&](const std::string& card_id) { return repository.list_superseded_by_card_id(card_id); },
		},
		id);
}

std::int64_t CardService::count(const cards::CardCountOptions& options) {
	pg::Session session(pool_);
	return cards::PgCardRepository(session).count(options);
}

std::vector<cards::CardRevision> CardService::list_revisions(const std::string& card_id) {
	pg::Session session(pool_);
	return cards::PgCardRevisionRepository(session).list_by_card(card_id);
}

CloneCard CardService::create_manual(const ManualCardInput& input) {
	domain::CreateCardInput card;
	static_cast<domain::DistilledCard&>(card) = input;
	card.source_ref = input.source_ref ? *input.source_ref : "manual:" + ids::ulid();
	card.source_tier = input.source_tier.value_or(1);
	return save_with_embedding(card);
}

CloneCard CardService::create(const domain::CreateCardInput& input) { return save_with_embedding(input); }

CloneCard CardService::save_with_embedding(const domain::CreateCardInput& input) {
	{
		pg::Session session(pool_);
		if (auto existing = find_by_source_ref(session, input.source_ref)) return std::move(*existing);
	}
	domain::CreateCardInput checked = input;
	static_cast<domain::DistilledCard&>(checked) = public_card_gate_.check(input);
	return save_checked_with_embedding(checked);
}

CloneCard CardService::save_checked_with_embedding(const domain::CreateCardInput& input) {
	{
		pg::Session session(pool_);
		if (auto existing = find_by_source_ref(session, input.source_ref)) return std::move(*existing);
	}
	const CloneCard card = cards::build_new_card(input, id_factory_, clock_);
	const embedding::Vector vector = embed_card(card, "Card embedder returned no vector");

	pg::Session session(pool_);
	return session.transaction([&]() -> CloneCard {
		cards::lock_card_store(session);
		//埋め込みを待つ間に別の呼び出しが同じ出典のカードを足していたら、それを使う
		if (auto concurrent = find_by_source_ref(session, input.source_ref)) return std::move(*concurrent);
		insert_with_vector(session, card, vector);
		return card;
	});
}

CloneCard CardService::replace_checked_with_embedding(const domain::CreateCardInput& input, const std::string& superseded_card_id) {
	//同じ出典のカードがもうあれば、足さずに置き換えのつながりだけを張る。やり直しで自分自身が見つかったときは何もしない
	const auto reuse_existing = [&](pg::Session& session) {
		auto existing = find_by_source_ref(session, input.source_ref);
		if (existing && existing->id != superseded_card_id) link_superseded(session, superseded_card_id, existing->id);
		return existing;
	};
	{
		pg::Session session(pool_);
		(void)cards::PgCardRepository(session).require_by_id(superseded_card_id);
		auto existing = session.transaction([&] {
			cards::lock_card_store(session);
			return reuse_existing(session);
		});
		if (existing) return std::move(*existing);
	}
	const CloneCard card = cards::build_new_card(input, id_factory_, clock_);
	const embedding::Vector vector = embed_card(card, "Card embedder returned no vector");

	pg::Session session(pool_);
	return session.transaction([&]() -> CloneCard {
		cards::lock_card_store(session);
		if (auto concurrent = reuse_existing(session)) return std::move(*concurrent);
		//前のカードの行を先に押さえる。足してから押さえると、行を持って書き込み版 (genius_write_versions) を待つ評価の transaction と待ち合う
		if (!cards::PgCardRepository(session).get_by_id_for_update(superseded_card_id)) throw std::runtime_error("Card not found: " + superseded_card_id);
		insert_with_vector(session, card, vector);
		link_superseded(session, superseded_card_id, card.id);
		return card;
	});
}

std::optional<CloneCard> CardService::patch(const std::string& id, const domain::CardPatch& patch, const std::string& changed_by) {
	CloneCard current;
	CloneCard updated;
	{
		pg::Session session(pool_);
		cards::PgCardRepository repository(session, { .id_factory = id_factory_, .clock = clock_ });
		auto found = repository.get_by_id(id);
		if (!found) return std::nullopt;
		current = std::move(*found);
		updated = repository.prepare_patch(current, patch);
	}
	const bool content_changed = patch.situation || patch.judgment || patch.rationale;
	const bool is_promotion = current.visibility == "sensitive" && updated.visibility == "public";
	if (updated.visibility == "public" && (is_promotion || content_changed || patch.tags)) {
		const domain::DistilledCard checked = public_card_gate_.check(updated);
		//昇格を確認が断ったら、黙って sensitive に落とさずに断る。降格 (public → sensitive) は確認を通さず、いつでもよい
		if (is_promotion && checked.visibility != "public") throw CardPromotionRejectedError(id);
		static_cast<domain::DistilledCard&>(updated) = checked;
	}
	std::optional<embedding::Vector> vector;
	if (content_changed || patch.domain || patch.visibility || updated.visibility != current.visibility) {
		vector = embed_card(updated, "Card embedder returned no vector for patch");
	}
	const auto changed_fields = cards::changed_card_columns(current, updated);
	const bool record_revision = std::ranges::any_of(REVISION_TRACKED_COLUMNS,
		[&](std::string_view column) { return std::ranges::find(changed_fields, column) != changed_fields.end(); });
	//人が退役を解いたら、評価によるアーカイブの状態も一緒に解く。基準の時刻をここで進めないと、解く前に積まれた poor だけで
	//次の 1 件が届いた瞬間に落とし直される (spec/feature/card-feedback.md §4)
	const bool reactivated = current.retired_at && !updated.retired_at;

	pg::Session session(pool_);
	session.transaction([&] {
		cards::lock_card_store(session);
		cards::PgCardRepository repository(session, { .id_factory = id_factory_, .clock = clock_ });
		repository.save(updated);
		if (reactivated) repository.clear_feedback_archive(id);
		if (vector) embedding::PgVectorStore(session, embedder_.dimension()).upsert(updated.id, *vector);
		if (record_revision) {
			(void)cards::PgCardRevisionRepository(session, { .id_factory = {}, .clock = clock_ }).record(id, changed_fields, changed_by);
		}
	});
	return updated;
}

void CardService::mark_superseded(const std::string& card_id, const std::string& replacement_id) {
	pg::Session session(pool_);
	session.transaction([&] {
		cards::lock_card_store(session);
		link_superseded(session, card_id, replacement_id);
	});
}

embedding::Vector CardService::embed_card(const domain::DistilledCard& card, const char* missing_message) {
	const std::string text = domain::card_embedding_text(card);
	auto vectors = embedder_.embed(std::span<const std::string>(&text, 1));
	if (vectors.empty()) throw std::runtime_error(missing_message);
	return std::move(vectors.front());
}

std::optional<CloneCard> CardService::find_by_source_ref(pg::Session& session, const std::string& source_ref) {
	const auto rows = session.query("SELECT id FROM clone_cards WHERE source_ref = $1", { source_ref });
	if (rows.empty()) return std::nullopt;
	return cards::PgCardRepository(session).require_by_id(pg::required_text(rows[0], 0, "id"));
}

void CardService::insert_with_vector(pg::Session& session, const CloneCard& card, const embedding::Vector& vector) {
	cards::PgCardRepository(session).insert(card);
	embedding::PgVectorStore(session, embedder_.dimension()).insert(card.id, vector);
}

void CardService::link_superseded(pg::Session& session, const std::string& card_id, const std::string& replacement_id) {
	cards::PgCardRepository repository(session, { .id_factory = id_factory_, .clock = clock_ });
	if (!repository.get_by_id(replacement_id)) throw std::runtime_error("Replacement card not found: " + replacement_id);
	//行を押さえてから読む: 読んでから書くまでに評価のアーカイブが入っても、その退役を消さない
	const auto current = repository.get_by_id_for_update(card_id);
	if (!current) throw std::runtime_error("Card not found: " + card_id);
	if (current->superseded_by == replacement_id) return;
	if (current->superseded_by) throw std::runtime_error("Card " + card_id + " is already superseded by " + *current->superseded_by);
	domain::CardPatch patch;
	patch.superseded_by = std::optional<std::string>(replacement_id);
	(void)repository.update(card_id, patch);
}

}
