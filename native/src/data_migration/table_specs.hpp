// Domain: data-migration
#pragma once
//SQLite (版 13) から PostgreSQL へ移す表と列の一覧 (spec/plan/cpp-port-cutover.md の 3 章)
//  並びは外部キーの親から。PostgreSQL 版だけの表 (genius_write_versions・card_outcome_proposals*) と、挿入順の列 seq は入れない
#include <span>
#include <string_view>

namespace gn::data_migration {

enum class ColumnKind {
	text,
	integer,	//SQLite の INTEGER の値だけ。小数が入っていれば止める (丸めない)
	real,		//INTEGER の値も受ける (mtime_ms は INTEGER の列に小数が入る)
	blob,
	vector,		//sqlite-vec の float32 リトルエンディアンの blob ⇔ pgvector
};

struct ColumnSpec {
	std::string_view name;
	ColumnKind kind = ColumnKind::text;
};

struct TableSpec {
	std::string_view name;
	std::span<const ColumnSpec> columns;
	//SQLite 版が rowid の順で並べる表。PostgreSQL の seq を同じ順に振り、比べるときも順番を含める
	bool insertion_order = false;
};

inline constexpr int SOURCE_SCHEMA_VERSION = 13;
inline constexpr std::string_view CATEGORY_TABLE = "card_categories";

std::span<const TableSpec> table_specs();

}
