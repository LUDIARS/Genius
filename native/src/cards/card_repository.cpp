#include "cards/card_repository.hpp"

#include <stdexcept>
#include <unordered_set>
#include <utility>

#include "cards/active_card_sql.hpp"
#include "cards/card_row.hpp"
#include "domain/card_schema.hpp"
#include "domain/validation_error.hpp"
#include "text/js_string.hpp"

namespace gn::cards {
namespace {

using domain::CloneCard;
using lapilli::sqlite::Statement;

constexpr std::int64_t MAX_SAFE_INTEGER = 9007199254740991LL;

void assert_pagination_integer(std::int64_t value, const char* name, std::int64_t minimum) {
	if (value < minimum || value > MAX_SAFE_INTEGER) {
		throw std::invalid_argument(std::string(name) + " must be an integer >= " + std::to_string(minimum));
	}
}

//ORDER BY を決まった列から組み立てる。並べ替えの列が重なってもページが揺れないよう id を後ろに足す
std::string build_order_by(const std::string& sort, const std::string& order) {
	std::string column;
	if (sort == "createdAt") column = "created_at";
	else if (sort == "confidence") column = "confidence";
	else throw std::invalid_argument("Unsupported card sort field: " + sort);
	if (order != "asc" && order != "desc") throw std::invalid_argument("Unsupported card sort order: " + order);
	const std::string direction = order == "asc" ? "ASC" : "DESC";
	return column + " " + direction + ", id " + direction;
}

//作るときの入力を整える。decided_by / discard_reason は必ず確定させる (省略 = null)
struct NormalizedCreate {
	domain::DistilledCard card;
	std::string source_ref;
	int source_tier = 1;
	std::optional<std::string> decided_by;
	std::optional<std::string> discard_reason;
};

NormalizedCreate normalize_create_input(const domain::DistilledCard& distilled, const std::string& source_ref, int source_tier,
	const std::optional<std::string>& decided_by, const std::optional<std::string>& discard_reason) {
	NormalizedCreate out;
	out.card = domain::parse_distilled_card(distilled);
	out.source_ref = text::js_trim(source_ref);
	if (out.source_ref.empty()) throw std::invalid_argument("sourceRef must not be empty");
	if (source_tier != 1 && source_tier != 2) throw std::invalid_argument("sourceTier must be 1 or 2");
	out.source_tier = source_tier;
	if (decided_by) out.decided_by = domain::parse_decision_author(*decided_by);
	if (discard_reason) out.discard_reason = domain::parse_discard_reason(*discard_reason);
	return out;
}

//null = active。それ以外は使える epoch ms (正の安全な整数)
void assert_retired_at(const std::optional<std::int64_t>& retired_at) {
	if (retired_at && (*retired_at <= 0 || *retired_at > MAX_SAFE_INTEGER)) {
		throw std::invalid_argument("card retiredAt must be a positive epoch-millisecond integer or null");
	}
}

//discard の 2 列は揃って付くか、どちらも付かない (migration 013 の CHECK)
void assert_discard_pair(const std::optional<std::int64_t>& discarded_at, const std::optional<std::string>& reason) {
	if (discarded_at.has_value() != reason.has_value()) {
		throw std::invalid_argument("card discardedAt and discardReason must be set together");
	}
	if (discarded_at && (*discarded_at <= 0 || *discarded_at > MAX_SAFE_INTEGER)) {
		throw std::invalid_argument("card discardedAt must be a positive epoch-millisecond integer or null");
	}
}

CloneCard assert_clone_card(const CloneCard& card) {
	const NormalizedCreate normalized = normalize_create_input(card, card.source_ref, card.source_tier, card.decided_by, card.discard_reason);
	if (text::js_trim(card.id).empty()) throw std::invalid_argument("card id must not be empty");
	if (card.created_at < -MAX_SAFE_INTEGER || card.created_at > MAX_SAFE_INTEGER || card.updated_at < -MAX_SAFE_INTEGER ||
		card.updated_at > MAX_SAFE_INTEGER) {
		throw std::invalid_argument("card timestamps must be epoch-millisecond integers");
	}
	if (card.superseded_by && *card.superseded_by == card.id) throw std::invalid_argument("a card cannot supersede itself");
	assert_retired_at(card.retired_at);
	assert_discard_pair(card.discarded_at, normalized.discard_reason);
	CloneCard out;
	static_cast<domain::DistilledCard&>(out) = normalized.card;
	out.id = card.id;
	out.source_ref = normalized.source_ref;
	out.source_tier = normalized.source_tier;
	out.decided_by = normalized.decided_by;
	out.superseded_by = card.superseded_by;
	out.retired_at = card.retired_at;
	out.discarded_at = card.discarded_at;
	out.discard_reason = normalized.discard_reason;
	out.created_at = card.created_at;
	out.updated_at = card.updated_at;
	return out;
}

}

CardRepository::CardRepository(lapilli::sqlite::Database& database, CardRepositoryOptions options)
	: database_(database),
	  id_factory_(options.id_factory ? std::move(options.id_factory) : ids::IdFactory(ids::ulid)),
	  clock_(options.clock ? std::move(options.clock) : clock::Clock(clock::now_ms)) {}

std::string CardRepository::write_version() {
	auto statement = database_.prepare("PRAGMA data_version");
	const auto version = statement.first([](const Statement& row) { return row.column_int64(0); });
	if (!version) throw std::runtime_error("SQLite PRAGMA data_version did not return a safe integer");
	return std::to_string(local_write_version_) + ":" + std::to_string(*version);
}

CloneCard CardRepository::prepare_create(const domain::CreateCardInput& input) {
	const NormalizedCreate normalized = normalize_create_input(input, input.source_ref, input.source_tier, input.decided_by, input.discard_reason);
	const std::int64_t timestamp = clock_();
	CloneCard card;
	static_cast<domain::DistilledCard&>(card) = normalized.card;
	card.id = id_factory_();
	card.source_ref = normalized.source_ref;
	card.source_tier = normalized.source_tier;
	card.decided_by = normalized.decided_by;
	card.discard_reason = normalized.discard_reason;
	if (normalized.discard_reason) card.discarded_at = timestamp;
	card.created_at = timestamp;
	card.updated_at = timestamp;
	return card;
}

CloneCard CardRepository::create(const domain::CreateCardInput& input) {
	CloneCard card = prepare_create(input);
	insert(card);
	return card;
}

void CardRepository::insert(const CloneCard& card) {
	const CloneCard n = assert_clone_card(card);
	assert_supersede_chain(n.id, n.superseded_by);
	auto statement = database_.prepare(
		"INSERT INTO clone_cards(\n"
		"  id, domain, visibility, category, situation, judgment, rationale, tags,\n"
		"  source_ref, source_tier, confidence, decided_by, superseded_by, retired_at,\n"
		"  discarded_at, discard_reason, created_at, updated_at\n"
		") VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)");
	statement.bind_all(n.id, n.domain, n.visibility, n.category, n.situation, n.judgment, n.rationale, encode_tags(n.tags),
		n.source_ref, static_cast<std::int64_t>(n.source_tier), n.confidence, n.decided_by, n.superseded_by, n.retired_at,
		n.discarded_at, n.discard_reason, n.created_at, n.updated_at);
	statement.run();
	++local_write_version_;
}

void CardRepository::save(const CloneCard& card) {
	const CloneCard n = assert_clone_card(card);
	assert_supersede_chain(n.id, n.superseded_by);
	auto statement = database_.prepare(
		"UPDATE clone_cards SET\n"
		"  domain = ?, visibility = ?, category = ?, situation = ?, judgment = ?,\n"
		"  rationale = ?, tags = ?, source_ref = ?, source_tier = ?, confidence = ?,\n"
		"  decided_by = ?, superseded_by = ?, retired_at = ?, created_at = ?, updated_at = ?\n"
		"WHERE id = ?");
	statement.bind_all(n.domain, n.visibility, n.category, n.situation, n.judgment, n.rationale, encode_tags(n.tags), n.source_ref,
		static_cast<std::int64_t>(n.source_tier), n.confidence, n.decided_by, n.superseded_by, n.retired_at, n.created_at,
		n.updated_at, n.id);
	if (statement.run().changes != 1) throw std::runtime_error("Card not found: " + n.id);
	++local_write_version_;
}

bool CardRepository::archive_by_feedback(const std::string& id) {
	const std::int64_t now = clock_();
	auto statement = database_.prepare(
		"UPDATE clone_cards\n"
		"   SET retired_at = ?, retired_reason = 'feedback', updated_at = ?\n"
		" WHERE id = ? AND retired_at IS NULL");
	statement.bind_all(now, now, id);
	const bool archived = statement.run().changes == 1;
	//落ちたときだけ版を進める (既に退役済みの no-op でキャッシュを捨てない)
	if (archived) ++local_write_version_;
	return archived;
}

std::optional<std::int64_t> CardRepository::feedback_reset_at(const std::string& id) {
	auto statement = database_.prepare("SELECT feedback_reset_at FROM clone_cards WHERE id = ?");
	statement.bind_all(id);
	const auto row = statement.first([](const Statement& r) { return r.column_optional<std::int64_t>(0); });
	return row ? *row : std::nullopt;
}

bool CardRepository::is_archived_by_feedback(const std::string& id) {
	auto statement = database_.prepare(
		"SELECT (retired_at IS NOT NULL AND retired_reason = 'feedback') AS archived\n"
		"  FROM clone_cards WHERE id = ?");
	statement.bind_all(id);
	const auto row = statement.first([](const Statement& r) { return r.column_int64(0); });
	return row && *row == 1;
}

void CardRepository::clear_feedback_archive(const std::string& id) {
	const std::int64_t reset_at = clock_();
	auto statement = database_.prepare(
		"UPDATE clone_cards\n"
		"   SET retired_reason = NULL,\n"
		"       feedback_reset_at = MAX(\n"
		"         ?,\n"
		"         COALESCE((SELECT MAX(created_at) FROM card_feedback WHERE card_id = ?), 0)\n"
		"       )\n"
		" WHERE id = ?");
	statement.bind_all(reset_at, id, id);
	statement.run();
	++local_write_version_;
}

std::optional<CloneCard> CardRepository::get_by_id(const std::string& id) {
	auto statement = database_.prepare("SELECT " + CLONE_CARD_COLUMNS + " FROM clone_cards WHERE id = ?");
	statement.bind_all(id);
	return statement.first([](const Statement& row) { return map_clone_card_row(row); });
}

CloneCard CardRepository::require_by_id(const std::string& id) {
	auto card = get_by_id(id);
	if (!card) throw std::runtime_error("Card not found: " + id);
	return std::move(*card);
}

CloneCard CardRepository::prepare_patch(const CloneCard& card, const domain::CardPatch& patch) {
	domain::DistilledCard merged;
	merged.domain = patch.domain ? domain::parse_domain(*patch.domain) : card.domain;
	merged.visibility = patch.visibility ? domain::parse_visibility(*patch.visibility) : card.visibility;
	merged.category = patch.category ? *patch.category : card.category;
	merged.situation = patch.situation.value_or(card.situation);
	merged.judgment = patch.judgment.value_or(card.judgment);
	merged.rationale = patch.rationale.value_or(card.rationale);
	merged.tags = patch.tags.value_or(card.tags);
	merged.confidence = patch.confidence.value_or(card.confidence);
	const domain::DistilledCard distilled = domain::parse_distilled_card(merged);

	const std::optional<std::string> superseded_by = patch.superseded_by ? *patch.superseded_by : card.superseded_by;
	if (superseded_by && *superseded_by == card.id) throw std::invalid_argument("a card cannot supersede itself");
	assert_supersede_chain(card.id, superseded_by);

	CloneCard out = card;
	static_cast<domain::DistilledCard&>(out) = distilled;
	out.superseded_by = superseded_by;
	out.retired_at = next_retired_at(card, patch.retired);
	out.updated_at = clock_();
	return out;
}

CloneCard CardRepository::update(const std::string& id, const domain::CardPatch& patch) {
	CloneCard updated = prepare_patch(require_by_id(id), patch);
	save(updated);
	return updated;
}

std::vector<CloneCard> CardRepository::read_cards(Statement& statement) {
	std::vector<CloneCard> cards;
	statement.for_each([&](const Statement& row) { cards.push_back(map_clone_card_row(row)); });
	return cards;
}

std::vector<CloneCard> CardRepository::list(const CardListFilters& filters) {
	assert_pagination_integer(filters.limit, "limit", 1);
	assert_pagination_integer(filters.offset, "offset", 0);

	std::vector<std::string> clauses;
	std::vector<std::string> parameters;	//文字列の値だけ。limit / offset は後ろで整数として bind する
	if (filters.domain) {
		clauses.push_back("domain = ?");
		parameters.push_back(domain::parse_domain(*filters.domain));
	}
	if (filters.visibility) {
		clauses.push_back("visibility = ?");
		parameters.push_back(domain::parse_visibility(*filters.visibility));
	}
	if (filters.category) {
		const std::string category = text::js_trim(*filters.category);
		if (category.empty()) throw std::invalid_argument("category must not be empty");
		clauses.push_back("category = ?");
		parameters.push_back(category);
	}
	//active でない印はそれぞれ別に外す (UI が置き換え済みと退役済みを分けて見られるように、§5)
	if (!filters.include_superseded) clauses.push_back(not_superseded_condition());
	if (!filters.include_retired) clauses.push_back(not_retired_condition());
	if (!filters.include_discarded) clauses.push_back(not_discarded_condition());
	if (filters.tag) {
		const std::string tag = text::js_trim(*filters.tag);
		if (tag.empty()) throw std::invalid_argument("tag must not be empty");
		clauses.push_back("EXISTS (SELECT 1 FROM json_each(clone_cards.tags) WHERE value = ?)");
		parameters.push_back(tag);
	}
	if (filters.query) {
		const std::string query = text::js_trim(*filters.query);
		if (query.empty()) throw std::invalid_argument("query must not be empty");
		clauses.push_back("(situation LIKE ? OR judgment LIKE ? OR rationale LIKE ?)");
		const std::string like = "%" + query + "%";
		parameters.insert(parameters.end(), { like, like, like });
	}
	std::string where;
	for (const auto& clause : clauses) where += (where.empty() ? "WHERE " : " AND ") + clause;
	const std::string order_by = build_order_by(filters.sort, filters.order);

	auto statement = database_.prepare("SELECT " + CLONE_CARD_COLUMNS + "\n FROM clone_cards " + where + "\n ORDER BY " + order_by +
		"\n LIMIT ? OFFSET ?");
	int index = 0;
	for (const auto& value : parameters) statement.bind_text(++index, value);
	statement.bind_int64(++index, filters.limit);
	statement.bind_int64(++index, filters.offset);
	return read_cards(statement);
}

std::vector<CloneCard> CardRepository::list_superseded_by_card_id(const std::string& id) {
	auto statement = database_.prepare("SELECT " + CLONE_CARD_COLUMNS +
		"\n FROM clone_cards WHERE superseded_by = ?\n ORDER BY created_at ASC, id ASC");
	statement.bind_all(id);
	return read_cards(statement);
}

std::vector<CloneCard> CardRepository::list_page_after_id(const std::optional<std::string>& after_id, std::int64_t limit) {
	assert_pagination_integer(limit, "limit", 1);
	if (!after_id) {
		auto statement = database_.prepare("SELECT " + CLONE_CARD_COLUMNS + "\n FROM clone_cards ORDER BY id ASC LIMIT ?");
		statement.bind_all(limit);
		return read_cards(statement);
	}
	auto statement = database_.prepare("SELECT " + CLONE_CARD_COLUMNS + "\n FROM clone_cards WHERE id > ? ORDER BY id ASC LIMIT ?");
	statement.bind_all(*after_id, limit);
	return read_cards(statement);
}

std::int64_t CardRepository::count(const CardCountOptions& options) {
	std::string where;
	const auto add = [&](const std::string& condition) { where += (where.empty() ? " WHERE " : " AND ") + condition; };
	if (!options.include_superseded) add(not_superseded_condition());
	if (!options.include_retired) add(not_retired_condition());
	if (!options.include_discarded) add(not_discarded_condition());
	auto statement = database_.prepare("SELECT count(*) AS count FROM clone_cards" + where);
	const auto count = statement.first([](const Statement& row) { return row.column_int64(0); });
	if (!count) throw std::runtime_error("Card count query returned no row");
	return *count;
}

//退役の意図から保存する時刻を決める。退役済みをもう一度退役させても最初の時刻を保ち、戻すと消す
std::optional<std::int64_t> CardRepository::next_retired_at(const CloneCard& card, std::optional<bool> retired) {
	if (!retired) return card.retired_at;
	if (!*retired) return std::nullopt;
	return card.retired_at ? card.retired_at : std::optional<std::int64_t>(clock_());
}

void CardRepository::assert_supersede_chain(const std::string& card_id, const std::optional<std::string>& replacement_id) {
	std::optional<std::string> next = replacement_id;
	std::unordered_set<std::string> visited;
	while (next) {
		if (*next == card_id) throw std::invalid_argument("supersededBy would create a cycle for card " + card_id);
		if (visited.contains(*next)) throw std::invalid_argument("supersededBy chain already contains a cycle at card " + *next);
		visited.insert(*next);
		const auto replacement = get_by_id(*next);
		if (!replacement) throw std::invalid_argument("Superseding card not found: " + *next);
		next = replacement->superseded_by;
	}
}

}
