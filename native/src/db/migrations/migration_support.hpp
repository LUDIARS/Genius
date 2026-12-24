// Domain: persistence-schema
#pragma once
//マイグレーションの中で使う小さな部品
#include <cstdint>
#include <span>
#include <string>
#include <string_view>

#include <lapilli/sqlite.hpp>

namespace gn::db::migrations {

//表に列があるか。SQLite に ADD COLUMN IF NOT EXISTS は無いので、マイグレーションを手で冪等にするのに使う。
//表の名前は bind できないので、lapilli が識別子かどうかを確かめる (Node 版は PRAGMA の文字列に埋め込んでいた)
bool has_column(lapilli::sqlite::Database& database, std::string_view table, std::string_view column);

//統制語彙を CHECK の IN (...) に入れる形 ('a', 'b') にする。語彙は domain/ の定数だけを渡す (外部入力を渡さない)
std::string sql_in_list(std::span<const std::string_view> values);

//Date.now() と同じ (UNIX エポックからのミリ秒)
std::int64_t now_ms();

}
