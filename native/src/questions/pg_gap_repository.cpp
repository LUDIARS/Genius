// Domain: active-questioning
#include "questions/pg_gap_repository.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

#include "cards/active_card_sql.hpp"
#include "cards/card_row.hpp"
#include "cards/pg_card_row.hpp"
#include "domain/category.hpp"
#include "domain/safe_integer.hpp"
#include "json/parse.hpp"
#include "pg/values.hpp"
#include "questions/card_evidence.hpp"

namespace gn::questions {
namespace {

void assert_threshold(double value, const char* name) {
	if (!std::isfinite(value) || value <= 0 || value >= 1) throw std::invalid_argument(std::string(name) + " must be between 0 and 1");
}

void assert_limit(std::int64_t limit) {
	if (!domain::is_positive_safe_integer(limit)) throw std::invalid_argument("gap limit must be positive");
}

//計測の行の categories (JSON の文字列の配列)。壊れた行は「絞り込みなし」として読み、生の JSON を失敗の文面に出さない
std::vector<std::string> parse_categories(const std::optional<std::string>& raw) {
	if (!raw) return {};
	try {
		const json::Value value = json::parse(*raw);
		if (!value.is_array()) return {};
		std::vector<std::string> out;
		for (const auto& item : value.as_array()) {
			if (!item.is_string()) return {};
			out.push_back(item.as_string());
		}
		return out;
	} catch (const json::ParseError&) {
		return {};
	}
}

json::Value nullable_text(const std::optional<std::string>& value) { return value ? json::Value(*value) : json::Value(); }


}

PgGapRepository::PgGapRepository(pg::Session& session) : session_(session) {
	if (!has_category(std::string(domain::FALLBACK_CATEGORY))) {
		throw std::runtime_error("Controlled category vocabulary must contain " + std::string(domain::FALLBACK_CATEGORY));
	}
}

std::vector<GapEvidence> PgGapRepository::list_low_confidence(double threshold, std::int64_t limit) {
	assert_threshold(threshold, "low-confidence threshold");
	assert_limit(limit);
	pg::Params params;
	params.real(threshold).integer(limit);
	const auto rows = session_.query(
		"SELECT " + cards::CLONE_CARD_COLUMNS + " FROM clone_cards\n"
		" WHERE " + cards::active_card_clause() + " AND confidence < $1\n"
		"   AND NOT EXISTS (\n"
		"     SELECT 1 FROM question_targets AS targets\n"
		"      WHERE targets.target_kind = 'card' AND targets.target_id = clone_cards.id\n"
		"   )\n"
		" ORDER BY confidence ASC, updated_at DESC, id COLLATE \"C\" ASC LIMIT $2",
		params.views());
	std::vector<GapEvidence> gaps;
	for (const auto& row : rows) {
		const auto card = cards::map_pg_clone_card_row(row);
		json::Value signal = json::Value::object();
		signal.set("confidence", json::Value(card.confidence));
		gaps.push_back(card_gap("low-confidence", card, std::move(signal)));
	}
	return gaps;
}

std::vector<GapEvidence> PgGapRepository::list_retrieval_misses(double threshold, std::int64_t limit) {
	assert_threshold(threshold, "retrieval-miss threshold");
	assert_limit(limit);
	pg::Params params;
	params.real(threshold).integer(limit);
	const auto rows = session_.query(
		"SELECT id, text, domain, visibility, categories, top_similarity, result_count\n"
		"  FROM query_log\n"
		" WHERE (result_count = 0 OR top_similarity IS NULL OR top_similarity < $1)\n"
		"   AND NOT EXISTS (\n"
		"     SELECT 1 FROM question_targets AS targets\n"
		"      WHERE targets.target_kind = 'query_log' AND targets.target_id = query_log.id\n"
		"   )\n"
		" ORDER BY CASE WHEN result_count = 0 THEN 0 ELSE 1 END,\n"
		"          top_similarity ASC NULLS FIRST, created_at DESC, id COLLATE \"C\" ASC\n"
		" LIMIT $2",
		params.views());
	std::vector<GapEvidence> gaps;
	for (const auto& row : rows) {
		const std::string& id = pg::required_text(row, 0, "id");
		const auto row_domain = pg::optional_text(row, 2, "domain");
		const auto row_visibility = pg::optional_text(row, 3, "visibility");
		const auto categories = parse_categories(pg::optional_text(row, 4, "categories"));
		const auto top_similarity = pg::optional_text(row, 5, "top_similarity");
		GapEvidence gap;
		gap.gap_kind = "retrieval-miss";
		gap.domain = row_domain.value_or("work");
		//visibility の無い行はどちらか分からないので、ローカルの境界の内側 (sensitive) に置く
		gap.visibility = row_visibility.value_or("sensitive");
		gap.category = categories.size() == 1 && has_category(categories[0]) ? categories[0] : std::string(domain::FALLBACK_CATEGORY);
		gap.primary_target = { "query_log", id };
		gap.targets = { { "query_log", id } };
		json::Value evidence = json::Value::object();
		evidence.set("query", json::Value(pg::required_text(row, 1, "text")));
		evidence.set("domain", nullable_text(row_domain));
		evidence.set("visibility", nullable_text(row_visibility));
		json::Value::Array category_values;
		for (const auto& category : categories) category_values.emplace_back(category);
		evidence.set("categories", json::Value(std::move(category_values)));
		evidence.set("topSimilarity", top_similarity ? json::Value(pg::required_double(row, 5, "top_similarity")) : json::Value());
		evidence.set("resultCount", json::Value(static_cast<double>(pg::required_int(row, 6, "result_count"))));
		gap.prompt_evidence = std::move(evidence);
		gaps.push_back(std::move(gap));
	}
	return gaps;
}

std::vector<GapEvidence> PgGapRepository::list_curation(std::int64_t limit) {
	assert_limit(limit);
	pg::Params params;
	params.integer(limit);
	//clone_cards の主キーで GROUP BY するので、カードの他の列はそのまま選べる (PostgreSQL の関数従属)
	const auto rows = session_.query(
		"SELECT " + cards::qualified_clone_card_columns("cards") + ", max(revisions.changed_at) AS changed_at\n"
		"  FROM clone_card_revisions AS revisions\n"
		"  JOIN clone_cards AS cards ON cards.id = revisions.card_id\n"
		" WHERE " + cards::not_discarded_condition("cards") + " AND NOT EXISTS (\n"
		"   SELECT 1 FROM question_targets AS targets\n"
		"    WHERE targets.target_kind = 'card' AND targets.target_id = cards.id\n"
		" ) AND ((\n"
		"   cards.retired_at IS NOT NULL\n"
		"   AND EXISTS (SELECT 1 FROM json_array_elements_text(revisions.changed_fields::json) AS field(value) WHERE field.value = 'retired_at')\n"
		" ) OR (\n"
		"   cards.visibility = 'sensitive'\n"
		"   AND EXISTS (SELECT 1 FROM json_array_elements_text(revisions.changed_fields::json) AS field(value) WHERE field.value = 'visibility')\n"
		" ))\n"
		" GROUP BY cards.id\n"
		" ORDER BY changed_at DESC, cards.id COLLATE \"C\" ASC\n"
		" LIMIT $1",
		params.views());
	const std::size_t changed_at_column = rows.empty() ? 0 : rows[0].size() - 1;
	std::vector<GapEvidence> gaps;
	for (const auto& row : rows) {
		const auto card = cards::map_pg_clone_card_row(row);
		json::Value signal = json::Value::object();
		signal.set("changedAt", json::Value(static_cast<double>(pg::required_int(row, changed_at_column, "changed_at"))));
		signal.set("retired", json::Value(card.retired_at.has_value()));
		signal.set("visibility", json::Value(card.visibility));
		gaps.push_back(card_gap("curation", card, std::move(signal)));
	}
	return gaps;
}

std::vector<GapEvidence> PgGapRepository::list_category_gaps(std::int64_t limit) {
	assert_limit(limit);
	const auto rows = session_.query(
		"SELECT categories.name, count(cards.id) AS count\n"
		"  FROM card_categories AS categories\n"
		"  LEFT JOIN clone_cards AS cards\n"
		"    ON cards.category = categories.name AND " + cards::active_card_clause("cards") + "\n"
		" WHERE NOT EXISTS (\n"
		"   SELECT 1 FROM question_targets AS targets\n"
		"    WHERE targets.target_kind = 'category' AND targets.target_id = categories.name\n"
		" )\n"
		" GROUP BY categories.name\n"
		" ORDER BY count ASC, categories.name COLLATE \"C\" ASC");
	if (rows.empty()) return {};
	std::vector<std::int64_t> counts;
	for (const auto& row : rows) counts.push_back(pg::required_int(row, 1, "count"));
	std::vector<std::int64_t> sorted = counts;
	std::ranges::sort(sorted);
	const std::int64_t median = sorted[sorted.size() / 2];
	std::vector<GapEvidence> gaps;
	for (std::size_t i = 0; i < rows.size() && static_cast<std::int64_t>(gaps.size()) < limit; ++i) {
		if (counts[i] != 0 && counts[i] >= median) continue;
		const std::string& name = pg::required_text(rows[i], 0, "name");
		GapEvidence gap;
		gap.gap_kind = "category-gap";
		gap.domain = "work";
		//カテゴリだけの根拠には元の象限が無いので、安全な側 (sensitive) に置く
		gap.visibility = "sensitive";
		gap.category = name;
		gap.primary_target = { "category", name };
		gap.targets = { { "category", name } };
		json::Value evidence = json::Value::object();
		evidence.set("category", json::Value(name));
		evidence.set("activeCardCount", json::Value(static_cast<double>(counts[i])));
		evidence.set("medianActiveCount", json::Value(static_cast<double>(median)));
		gap.prompt_evidence = std::move(evidence);
		gaps.push_back(std::move(gap));
	}
	return gaps;
}

std::vector<domain::CloneCard> PgGapRepository::list_active_cards() {
	const auto rows = session_.query("SELECT " + cards::CLONE_CARD_COLUMNS + " FROM clone_cards\n WHERE " + cards::active_card_clause() + " ORDER BY id COLLATE \"C\" ASC");
	std::vector<domain::CloneCard> out;
	out.reserve(rows.size());
	for (const auto& row : rows) out.push_back(cards::map_pg_clone_card_row(row));
	return out;
}

bool PgGapRepository::has_category(const std::string& name) {
	return !session_.query("SELECT 1 AS one FROM card_categories WHERE name = $1 LIMIT 1", { name }).empty();
}

std::string PgGapRepository::category_or_fallback(const std::optional<std::string>& category) {
	return category && has_category(*category) ? *category : std::string(domain::FALLBACK_CATEGORY);
}

GapEvidence PgGapRepository::card_gap(const std::string& gap_kind, const domain::CloneCard& card, json::Value signal) {
	GapEvidence gap;
	gap.gap_kind = gap_kind;
	gap.domain = card.domain;
	gap.visibility = card.visibility;
	gap.category = category_or_fallback(card.category);
	gap.primary_target = { "card", card.id };
	gap.targets = { { "card", card.id } };
	json::Value evidence = json::Value::object();
	evidence.set("card", public_card_evidence(card));
	evidence.set("signal", std::move(signal));
	gap.prompt_evidence = std::move(evidence);
	return gap;
}

}
