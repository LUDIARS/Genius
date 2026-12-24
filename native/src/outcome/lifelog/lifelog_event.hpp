// Domain: judgment-outcome
#pragma once
//行動ログの出来事 (spec/feature/outcome-lifelog.md §3)。照合と判定の間だけ持ち、どこにも保存しない
//  text はローカルの埋め込みとローカルの LLM にだけ渡す。Discord の発言の本文と生の座標は、ここに入れる時点で落とす
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace gn::outcome {

struct LifelogEvent {
	std::string kind;
	std::string date;	//ローカルの日付 (YYYY-MM-DD)
	std::optional<std::string> memoria_id;	//まとめた数値は null
	std::string text;

	bool operator==(const LifelogEvent&) const = default;
};

struct LifelogCollection {
	std::vector<LifelogEvent> events;	//日付の順
	std::vector<std::string> skipped_kinds;	//API が無い (404) か、期間中のデータが無い種類
};

//集める期間 (epoch ms、両端を含む)
struct LifelogPeriod {
	std::int64_t from = 0;
	std::int64_t to = 0;
};

}
