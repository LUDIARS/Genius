// Domain: http-api
#include "stats/pg_stats_repository.hpp"

#include <stdexcept>
#include <utility>

#include "cards/active_card_sql.hpp"
#include "cards/card_row.hpp"
#include "pg/values.hpp"
#include "text/js_string.hpp"

namespace gn::stats {
namespace {

//1 回に受ける行。本文は 1 枚で最大 150 KiB ほどなので、結果の上限 (16 MiB) に収まる数にする
constexpr std::int64_t EXPORT_PAGE_ROWS = 64;

}

CloneStats PgStatsRepository::get() {
	const auto rows = session_.query(
		"SELECT count(*) FILTER (WHERE domain = 'work' AND visibility = 'public'),\n"
		"       count(*) FILTER (WHERE domain = 'work' AND visibility = 'sensitive'),\n"
		"       count(*) FILTER (WHERE domain = 'hobby' AND visibility = 'public'),\n"
		"       count(*) FILTER (WHERE domain = 'hobby' AND visibility = 'sensitive'),\n"
		"       count(*) FILTER (WHERE source_tier = 1),\n"
		"       count(*) FILTER (WHERE source_tier = 2),\n"
		"       count(*) FILTER (WHERE superseded_by IS NOT NULL),\n"
		"       count(*) FILTER (WHERE retired_at IS NOT NULL),\n"
		"       count(*) FILTER (WHERE discarded_at IS NOT NULL),\n"
		"       count(*) FILTER (WHERE " + cards::active_card_clause() + "),\n"
		"       count(*),\n"
		"       (SELECT max(finished_at) FROM distill_runs),\n"
		"       (SELECT count(*) FROM ingest_failures WHERE resolved_at IS NULL)\n"
		"  FROM clone_cards",
		{}, 1);
	if (rows.size() != 1) throw std::runtime_error("Stats query returned no row");
	const auto& row = rows[0];
	CloneStats stats;
	for (std::size_t i = 0; i < stats.quadrants.size(); ++i) stats.quadrants[i] = pg::required_int(row, i, QUADRANT_NAMES[i]);
	stats.tier1 = pg::required_int(row, 4, "tier1");
	stats.tier2 = pg::required_int(row, 5, "tier2");
	stats.superseded = pg::required_int(row, 6, "superseded");
	stats.retired = pg::required_int(row, 7, "retired");
	stats.discarded = pg::required_int(row, 8, "discarded");
	stats.active = pg::required_int(row, 9, "active");
	stats.total = pg::required_int(row, 10, "total");
	stats.last_ingest_at = pg::optional_int(row, 11, "last_ingest_at");
	stats.unresolved_ingest_failures = pg::required_int(row, 12, "unresolved_ingest_failures");
	return stats;
}

std::vector<PublicExportCard> PgStatsRepository::export_public(const std::optional<std::string>& category) {
	if (category && text::js_trim(*category).empty()) throw std::invalid_argument("export category filter must not be empty");
	//(created_at, id) の続きから 1 ページずつ読む。全ページを 1 つの snapshot で読み、途中の更新で抜けや重なりを作らない
	return session_.transaction([&] {
		session_.execute("SET TRANSACTION ISOLATION LEVEL REPEATABLE READ, READ ONLY");
		std::vector<PublicExportCard> exported;
		while (true) {
			pg::Params params;
			params.integer(EXPORT_PAGE_ROWS);
			int next = 1;
			std::string where = "visibility = 'public' AND " + cards::active_card_clause();
			if (category) {
				where += " AND category = $" + std::to_string(++next);
				params.text(*category);
			}
			if (!exported.empty()) {
				where += " AND (created_at, id COLLATE \"C\") > ($" + std::to_string(next + 1) + "::bigint, $" + std::to_string(next + 2) + ")";
				params.integer(exported.back().created_at).text(exported.back().id);
			}
			const auto rows = session_.query(
				"SELECT id, domain, category, situation, judgment, rationale, tags, source_tier, confidence, created_at, updated_at\n"
				"  FROM clone_cards WHERE " + where + "\n"
				" ORDER BY created_at ASC, id COLLATE \"C\" ASC LIMIT $1",
				params.views());
			for (const auto& row : rows) {
				PublicExportCard card;
				card.id = pg::required_text(row, 0, "id");
				card.domain = pg::required_text(row, 1, "domain");
				card.category = pg::optional_text(row, 2, "category");
				card.situation = pg::required_text(row, 3, "situation");
				card.judgment = pg::required_text(row, 4, "judgment");
				card.rationale = pg::required_text(row, 5, "rationale");
				card.tags = cards::decode_tags(pg::required_text(row, 6, "tags"), card.id);
				card.source_tier = static_cast<int>(pg::required_int(row, 7, "source_tier"));
				card.confidence = pg::required_double(row, 8, "confidence");
				card.created_at = pg::required_int(row, 9, "created_at");
				card.updated_at = pg::required_int(row, 10, "updated_at");
				exported.push_back(std::move(card));
			}
			if (rows.size() < static_cast<std::size_t>(EXPORT_PAGE_ROWS)) return exported;
		}
	});
}

}
