// Domain: judgment-outcome
//@implements SPEC-GENIUS-OUTCOME-LIFELOG
#pragma once
//Memoria の応答 → 行動ログの出来事 (spec/feature/outcome-lifelog.md §3)。通信はしない
//  - 出来事のテキストは空白を 1 つに詰めて頭の 300 文字まで
//  - Discord は本文を読まず、日ごと・種類ごとの件数にする。位置は訪問先の名前だけを読み、座標は読まない
//  - 応答の形が違えば LifelogReadError (黙って 0 件にしない)
#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

#include "json/value.hpp"
#include "outcome/lifelog/lifelog_event.hpp"

namespace gn::outcome {

//payload[key] の配列。無い・配列でないなら LifelogReadError (label は path)
const json::Value::Array& require_items(const json::Value& payload, std::string_view key, std::string_view label);

//日付の幅 (epoch の日の通し番号ではなく YYYY-MM-DD の文字列、両端を含む)
struct LifelogDates {
	std::string first;
	std::string last;

	bool contains(const std::string& date) const { return first <= date && date <= last; }
};

//Memoria の時刻 (ISO か SQLite の "YYYY-MM-DD HH:MM:SS" (UTC)) のローカルの日付。読めなければ空
std::string local_date_of(const json::Value* value);

//1 日分 (または 1 ページ分) の応答を出来事にして out の後ろに足す
void append_activity_events(const json::Value::Array& items, const std::string& date, std::vector<LifelogEvent>& out);
void append_work_time(const json::Value& payload, const std::string& date, std::vector<LifelogEvent>& out);
void append_apps(const json::Value::Array& items, const std::string& date, std::vector<LifelogEvent>& out);
void append_games(const json::Value::Array& items, const std::string& date, std::vector<LifelogEvent>& out);
void append_browsing(const json::Value& payload, const std::string& date, std::vector<LifelogEvent>& out);
void append_server_events(const json::Value::Array& items, const std::string& date, std::vector<LifelogEvent>& out);
void append_locations(const json::Value::Array& points, const std::string& date, std::vector<LifelogEvent>& out);
//期間の外の食事・タスクは飛ばす
void append_meals(const json::Value::Array& meals, const LifelogDates& dates, std::vector<LifelogEvent>& out);
void append_tasks(const json::Value::Array& tasks, const LifelogDates& dates, std::vector<LifelogEvent>& out);

//判断の前後で 1 日あたりの平均を比べる (/api/trends/*)。前後のどちらかに値のある日が無ければ何も足さない
struct TrendField {
	std::string_view kind;	//"trend_work_hours" など
	std::string_view field;	//応答の項目名
	std::string_view label;	//"1 日の作業時間" など
	std::string_view unit;	//"分" など
};
//items は日付の昇順でなくてよい。decided は判断日、last は期間の終わり。前の側は、後の側と同じ日数だけ取る
void append_trend(const json::Value::Array& items, const TrendField& field, const std::string& before_first, const std::string& decided,
	const std::string& last, std::vector<LifelogEvent>& out);

}
