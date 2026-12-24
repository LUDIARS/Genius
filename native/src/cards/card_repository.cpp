// Domain: cards-store
#include "cards/card_repository.hpp"

#include <stdexcept>
#include <utility>

#include "cards/active_card_sql.hpp"
#include "cards/card_row.hpp"

namespace gn::cards {
namespace {

using domain::CloneCard;
using lapilli::sqlite::Statement;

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
	return build_new_card(input, id_factory_, clock_);
}

CloneCard CardRepository::create(const domain::CreateCardInput& input) {
	CloneCard card = prepare_create(input);
	insert(card);
	return card;
}

void CardRepository::insert(const CloneCard& card) {
	const CloneCard n = check_clone_card(card);
	assert_supersede_chain(n.id, n.superseded_by, superseded_by_lookup());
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
	const CloneCard n = check_clone_card(card);
	assert_supersede_chain(n.id, n.superseded_by, superseded_by_lookup());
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
	return apply_card_patch(card, patch, superseded_by_lookup(), clock_);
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
	const CheckedListFilters checked = check_list_filters(filters);
	const std::string order_by = build_order_by(filters.sort, filters.order);

	std::vector<std::string> clauses;
	std::vector<std::string> parameters;	//文字列の値だけ。limit / offset は後ろで整数として bind する
	if (checked.domain) {
		clauses.push_back("domain = ?");
		parameters.push_back(*checked.domain);
	}
	if (checked.visibility) {
		clauses.push_back("visibility = ?");
		parameters.push_back(*checked.visibility);
	}
	if (checked.category) {
		clauses.push_back("category = ?");
		parameters.push_back(*checked.category);
	}
	//active でない印はそれぞれ別に外す (UI が置き換え済みと退役済みを分けて見られるように、§5)
	if (!filters.include_superseded) clauses.push_back(not_superseded_condition());
	if (!filters.include_retired) clauses.push_back(not_retired_condition());
	if (!filters.include_discarded) clauses.push_back(not_discarded_condition());
	if (checked.tag) {
		clauses.push_back("EXISTS (SELECT 1 FROM json_each(clone_cards.tags) WHERE value = ?)");
		parameters.push_back(*checked.tag);
	}
	if (checked.query) {
		clauses.push_back("(situation LIKE ? OR judgment LIKE ? OR rationale LIKE ?)");
		const std::string like = "%" + *checked.query + "%";
		parameters.insert(parameters.end(), { like, like, like });
	}
	std::string where;
	for (const auto& clause : clauses) where += (where.empty() ? "WHERE " : " AND ") + clause;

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

SupersededByLookup CardRepository::superseded_by_lookup() {
	return [this](const std::string& id) -> std::optional<std::optional<std::string>> {
		auto card = get_by_id(id);
		if (!card) return std::nullopt;
		return card->superseded_by;
	};
}

}
