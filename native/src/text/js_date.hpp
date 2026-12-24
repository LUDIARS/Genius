// Domain: native-foundation
#pragma once
//Date.parse と Date のローカル時刻の読み方を Node (V8) と同じ値で行う
//  受ける形は 2 つ (それ以外は std::nullopt = Date.parse の NaN。V8 の古い書式の解釈は全部はまねない):
//    1. ES の日時の書式: YYYY[-MM[-DD]] か ±YYYYYY…、続けて T (t) HH:mm[:ss[.小数]] と Z / ±HH:mm / ±HHmm。
//       日付だけは UTC、時刻があって時差が無ければローカル時刻
//    2. SQLite の datetime('now') の形 (V8 の古い書式の解釈で受けるもの): 前後の空白、YYYY-MM-DD と空白と
//       HH:mm[:ss[.小数]]、続けて Z / ±HH:mm / ±HHmm (無ければローカル時刻)
//  日は 31 まで受けて月をまたいで数える (2026-02-30 は 3 月 2 日、V8 と同じ)。24:00 は 24:00:00.000 だけ
//  ローカル時刻の夏時間の切り替わりは V8 と同じに扱う: 重なる時刻は早い方 (夏時間)、飛ぶ時刻は切り替わり前の時差
#include <optional>
#include <string>
#include <string_view>

namespace gn::text {

std::optional<double> js_date_parse(std::string_view text);

struct LocalYearMonth {
	long long year = 0;
	int month = 0;	//1〜12
};

//epoch からの ms をこのプロセスのタイムゾーン (TZ) のローカル時刻の年と月にする (Date#getFullYear / getMonth + 1)
LocalYearMonth local_year_month(double epoch_ms);

//同じローカル時刻での日の通し番号 (1970-01-01 = 0) と、その YYYY-MM-DD。日付を 1 日ずつ数えるのに使う
long long local_day_number(double epoch_ms);
std::string iso_date_of_day(long long day);

}
