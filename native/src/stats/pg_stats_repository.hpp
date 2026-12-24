// Domain: http-api
#pragma once
//統計の集計と公開の書き出しの PostgreSQL 版 (src/stats/stats-repository.ts の移植、W4b-4)
//  件数は 1 つの文でまとめて数える (別の接続が書いている間に読んでも、内訳と合計が食い違わない)
#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "pg/session.hpp"

namespace gn::stats {

struct CloneStats {
	//象限ごとの全カード (work:public・work:sensitive・hobby:public・hobby:sensitive の順)
	std::array<std::int64_t, 4> quadrants{};
	std::int64_t tier1 = 0;
	std::int64_t tier2 = 0;
	std::optional<std::int64_t> last_ingest_at;	//distill_runs の最後の finished_at
	std::int64_t superseded = 0;
	std::int64_t retired = 0;		//置き換え無しで退役したもの
	std::int64_t discarded = 0;		//終わったセッションの未回答の判断 (operations.md §14)。脇へ置いた量を見せるだけで、検索にも書き出しにも出ない
	std::int64_t active = 0;		//検索と書き出しに出るもの
	std::int64_t total = 0;
	std::int64_t unresolved_ingest_failures = 0;	//取りこぼしの見える化

	bool operator==(const CloneStats&) const = default;
};

inline constexpr std::array<const char*, 4> QUADRANT_NAMES{ "work:public", "work:sensitive", "hobby:public", "hobby:sensitive" };

//公開の書き出しの 1 枚。source_ref・判断者などは出さない (visibility は必ず public)
struct PublicExportCard {
	std::string id;
	std::string domain;
	std::optional<std::string> category;
	std::string situation;
	std::string judgment;
	std::string rationale;
	std::vector<std::string> tags;
	int source_tier = 1;
	double confidence = 0;
	std::int64_t created_at = 0;
	std::int64_t updated_at = 0;

	bool operator==(const PublicExportCard&) const = default;
};

class PgStatsRepository {
public:
	explicit PgStatsRepository(pg::Session& session) : session_(session) {}

	CloneStats get();
	//public で active なカードを古い順に。category が空白だけなら std::invalid_argument
	std::vector<PublicExportCard> export_public(const std::optional<std::string>& category = std::nullopt);

private:
	pg::Session& session_;
};

}
