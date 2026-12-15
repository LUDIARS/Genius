#include "cards/pg_card_repository.hpp"

#include <stdexcept>
#include <utility>

#include "cards/active_card_sql.hpp"
#include "cards/card_row.hpp"
#include "domain/card_schema.hpp"
#include "pg/values.hpp"

namespace gn::cards {
namespace {

using domain::CloneCard;

//SQLite の LIKE の大文字小文字の扱い (ASCII だけ) を PostgreSQL で同じにする
constexpr const char* ASCII_FOLD_FROM = "'ABCDEFGHIJKLMNOPQRSTUVWXYZ'";
constexpr const char* ASCII_FOLD_TO = "'abcdefghijklmnopqrstuvwxyz'";

std::string ascii_folded(const std::string& expression) {
	return std::string("translate(") + expression + ", " + ASCII_FOLD_FROM + ", " + ASCII_FOLD_TO + ")";
}

CloneCard map_row(const portus::DbRow& row) {
	CloneCard card;
	card.id = pg::required_text(row, 0, "id");
	card.domain = pg::required_text(row, 1, "domain");
	card.visibility = pg::required_text(row, 2, "visibility");
	card.category = pg::optional_text(row, 3, "category");
	card.situation = pg::required_text(row, 4, "situation");
	card.judgment = pg::required_text(row, 5, "judgment");
	card.rationale = pg::required_text(row, 6, "rationale");
	card.tags = decode_tags(pg::required_text(row, 7, "tags"), card.id);
	card.source_ref = pg::required_text(row, 8, "source_ref");
	card.source_tier = static_cast<int>(pg::required_int(row, 9, "source_tier"));
	card.confidence = pg::required_double(row, 10, "confidence");
	card.decided_by = pg::optional_text(row, 11, "decided_by");
	card.superseded_by = pg::optional_text(row, 12, "superseded_by");
	card.retired_at = pg::optional_int(row, 13, "retired_at");
	card.discarded_at = pg::optional_int(row, 14, "discarded_at");
	const auto reason = pg::optional_text(row, 15, "discard_reason");
	if (reason) card.discard_reason = domain::parse_discard_reason(*reason);
	card.created_at = pg::required_int(row, 16, "created_at");
	card.updated_at = pg::required_int(row, 17, "updated_at");
	return card;
}

std::vector<CloneCard> map_rows(const std::vector<portus::DbRow>& rows) {
	std::vector<CloneCard> cards;
	cards.reserve(rows.size());
	for (const auto& row : rows) cards.push_back(map_row(row));
	return cards;
}

//$n を順に振る
class Placeholders {
public:
	std::string next() { return "$" + std::to_string(++count_); }

private:
	int count_ = 0;
};

}

PgCardRepository::PgCardRepository(pg::Session& session, PgCardRepositoryOptions options)
	: session_(session),
	  id_factory_(options.id_factory ? std::move(options.id_factory) : ids::IdFactory(ids::ulid)),
	  clock_(options.clock ? std::move(options.clock) : clock::Clock(clock::now_ms)) {}

std::string PgCardRepository::write_version() {
	const auto rows = session_.query("SELECT version FROM genius_write_versions WHERE name = 'clone_cards'");
	if (rows.size() != 1) throw std::runtime_error("genius_write_versions has no clone_cards row (run genius migrate --postgres)");
	return "pg:" + std::to_string(pg::required_int(rows[0], 0, "version"));
}

CloneCard PgCardRepository::prepare_create(const domain::CreateCardInput& input) { return build_new_card(input, id_factory_, clock_); }

CloneCard PgCardRepository::create(const domain::CreateCardInput& input) {
	CloneCard card = prepare_create(input);
	insert(card);
	return card;
}

void PgCardRepository::insert(const CloneCard& card) {
	const CloneCard n = check_clone_card(card);
	assert_supersede_chain(n.id, n.superseded_by, superseded_by_lookup());
	pg::Params params;
	params.text(n.id).text(n.domain).text(n.visibility).text(n.category).text(n.situation).text(n.judgment).text(n.rationale)
		.text(encode_tags(n.tags)).text(n.source_ref).integer(n.source_tier).real(n.confidence).text(n.decided_by).text(n.superseded_by)
		.integer(n.retired_at).integer(n.discarded_at).text(n.discard_reason).integer(n.created_at).integer(n.updated_at);
	session_.execute(
		"INSERT INTO clone_cards(\n"
		"  id, domain, visibility, category, situation, judgment, rationale, tags,\n"
		"  source_ref, source_tier, confidence, decided_by, superseded_by, retired_at,\n"
		"  discarded_at, discard_reason, created_at, updated_at\n"
		") VALUES ($1, $2, $3, $4, $5, $6, $7, $8, $9, $10, $11, $12, $13, $14, $15, $16, $17, $18)",
		params.views());
}

void PgCardRepository::save(const CloneCard& card) {
	const CloneCard n = check_clone_card(card);
	assert_supersede_chain(n.id, n.superseded_by, superseded_by_lookup());
	pg::Params params;
	params.text(n.domain).text(n.visibility).text(n.category).text(n.situation).text(n.judgment).text(n.rationale).text(encode_tags(n.tags))
		.text(n.source_ref).integer(n.source_tier).real(n.confidence).text(n.decided_by).text(n.superseded_by).integer(n.retired_at)
		.integer(n.created_at).integer(n.updated_at).text(n.id);
	const auto rows = session_.query(
		"UPDATE clone_cards SET\n"
		"  domain = $1, visibility = $2, category = $3, situation = $4, judgment = $5,\n"
		"  rationale = $6, tags = $7, source_ref = $8, source_tier = $9, confidence = $10,\n"
		"  decided_by = $11, superseded_by = $12, retired_at = $13, created_at = $14, updated_at = $15\n"
		"WHERE id = $16 RETURNING id",
		params.views());
	if (rows.size() != 1) throw std::runtime_error("Card not found: " + n.id);
}

bool PgCardRepository::archive_by_feedback(const std::string& id) {
	const std::int64_t now = clock_();
	pg::Params params;
	params.integer(now).text(id);
	const auto rows = session_.query(
		"UPDATE clone_cards\n"
		"   SET retired_at = $1, retired_reason = 'feedback', updated_at = $1\n"
		" WHERE id = $2 AND retired_at IS NULL RETURNING id",
		params.views());
	return rows.size() == 1;
}

std::optional<std::int64_t> PgCardRepository::feedback_reset_at(const std::string& id) {
	const auto rows = session_.query("SELECT feedback_reset_at FROM clone_cards WHERE id = $1", { id });
	if (rows.empty()) return std::nullopt;
	return pg::optional_int(rows[0], 0, "feedback_reset_at");
}

bool PgCardRepository::is_archived_by_feedback(const std::string& id) {
	const auto rows = session_.query(
		"SELECT (retired_at IS NOT NULL AND retired_reason IS NOT DISTINCT FROM 'feedback') AS archived\n"
		"  FROM clone_cards WHERE id = $1",
		{ id });
	return !rows.empty() && pg::required_bool(rows[0], 0, "archived");
}

void PgCardRepository::clear_feedback_archive(const std::string& id) {
	const std::int64_t reset_at = clock_();
	pg::Params params;
	params.integer(reset_at).text(id);
	session_.execute(
		"UPDATE clone_cards\n"
		"   SET retired_reason = NULL,\n"
		"       feedback_reset_at = GREATEST(\n"
		"         $1::bigint,\n"
		"         COALESCE((SELECT MAX(created_at) FROM card_feedback WHERE card_id = $2), 0)\n"
		"       )\n"
		" WHERE id = $2",
		params.views());
}

std::optional<CloneCard> PgCardRepository::get_by_id(const std::string& id) {
	const auto rows = session_.query("SELECT " + CLONE_CARD_COLUMNS + " FROM clone_cards WHERE id = $1", { id });
	if (rows.empty()) return std::nullopt;
	return map_row(rows[0]);
}

CloneCard PgCardRepository::require_by_id(const std::string& id) {
	auto card = get_by_id(id);
	if (!card) throw std::runtime_error("Card not found: " + id);
	return std::move(*card);
}

CloneCard PgCardRepository::prepare_patch(const CloneCard& card, const domain::CardPatch& patch) {
	return apply_card_patch(card, patch, superseded_by_lookup(), clock_);
}

CloneCard PgCardRepository::update(const std::string& id, const domain::CardPatch& patch) {
	CloneCard updated = prepare_patch(require_by_id(id), patch);
	save(updated);
	return updated;
}

std::vector<CloneCard> PgCardRepository::list(const CardListFilters& filters) {
	const CheckedListFilters checked = check_list_filters(filters);
	const std::string order_by = build_order_by(filters.sort, filters.order, " COLLATE \"C\"");

	Placeholders next;
	pg::Params params;
	std::vector<std::string> clauses;
	if (checked.domain) {
		clauses.push_back("domain = " + next.next());
		params.text(*checked.domain);
	}
	if (checked.visibility) {
		clauses.push_back("visibility = " + next.next());
		params.text(*checked.visibility);
	}
	if (checked.category) {
		clauses.push_back("category = " + next.next());
		params.text(*checked.category);
	}
	if (!filters.include_superseded) clauses.push_back(not_superseded_condition());
	if (!filters.include_retired) clauses.push_back(not_retired_condition());
	if (!filters.include_discarded) clauses.push_back(not_discarded_condition());
	if (checked.tag) {
		clauses.push_back("EXISTS (SELECT 1 FROM json_array_elements_text(clone_cards.tags::json) AS tag(value) WHERE tag.value = " +
			next.next() + ")");
		params.text(*checked.tag);
	}
	if (checked.query) {
		const std::string pattern = ascii_folded(next.next());
		params.text("%" + *checked.query + "%");
		clauses.push_back("(" + ascii_folded("situation") + " LIKE " + pattern + " ESCAPE '' OR " + ascii_folded("judgment") + " LIKE " +
			pattern + " ESCAPE '' OR " + ascii_folded("rationale") + " LIKE " + pattern + " ESCAPE '')");
	}
	std::string where;
	for (const auto& clause : clauses) where += (where.empty() ? "WHERE " : " AND ") + clause;
	const std::string limit = next.next();
	const std::string offset = next.next();
	params.integer(filters.limit).integer(filters.offset);
	return map_rows(session_.query("SELECT " + CLONE_CARD_COLUMNS + "\n FROM clone_cards " + where + "\n ORDER BY " + order_by + "\n LIMIT " +
		limit + " OFFSET " + offset, params.views()));
}

std::vector<CloneCard> PgCardRepository::list_superseded_by_card_id(const std::string& id) {
	return map_rows(session_.query("SELECT " + CLONE_CARD_COLUMNS +
		"\n FROM clone_cards WHERE superseded_by = $1\n ORDER BY created_at ASC, id COLLATE \"C\" ASC", { id }));
}

std::vector<CloneCard> PgCardRepository::list_page_after_id(const std::optional<std::string>& after_id, std::int64_t limit) {
	assert_pagination_integer(limit, "limit", 1);
	pg::Params params;
	if (!after_id) {
		params.integer(limit);
		return map_rows(session_.query("SELECT " + CLONE_CARD_COLUMNS + "\n FROM clone_cards ORDER BY id COLLATE \"C\" ASC LIMIT $1", params.views()));
	}
	params.text(*after_id).integer(limit);
	return map_rows(session_.query("SELECT " + CLONE_CARD_COLUMNS +
		"\n FROM clone_cards WHERE id COLLATE \"C\" > $1 ORDER BY id COLLATE \"C\" ASC LIMIT $2", params.views()));
}

std::int64_t PgCardRepository::count(const CardCountOptions& options) {
	std::string where;
	const auto add = [&](const std::string& condition) { where += (where.empty() ? " WHERE " : " AND ") + condition; };
	if (!options.include_superseded) add(not_superseded_condition());
	if (!options.include_retired) add(not_retired_condition());
	if (!options.include_discarded) add(not_discarded_condition());
	const auto rows = session_.query("SELECT count(*) AS count FROM clone_cards" + where);
	if (rows.size() != 1) throw std::runtime_error("Card count query returned no row");
	return pg::required_int(rows[0], 0, "count");
}

SupersededByLookup PgCardRepository::superseded_by_lookup() {
	return [this](const std::string& id) -> std::optional<std::optional<std::string>> {
		const auto rows = session_.query("SELECT superseded_by FROM clone_cards WHERE id = $1", { id });
		if (rows.empty()) return std::nullopt;
		return pg::optional_text(rows[0], 0, "superseded_by");
	};
}

}
