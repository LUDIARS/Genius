// Domain: data-migration
#pragma once
//Node 版の DB (SQLite、版 13) の中身を PostgreSQL へ移す (spec/plan/cpp-port-cutover.md の 3 章)
//  - 元の DB は読むだけ。1 つの読み取りの transaction で読むので、途中の書き込みは混ざらない (それでも Node 版は止めてから使う)
//  - 先は 1 つの transaction。どの表にもまだ行が無いことを確かめてから入れ、最後に件数と中身を両側で比べる。
//    途中の失敗も食い違いも DataMigrationError で、先には何も残らない
//  - カテゴリはマイグレーションの入れた初期の語彙を消して、元の表で置き換える
//  - 失敗の文面は表・列の名前と件数・理由だけ (本文と接続先は書かない)
#include <cstdint>
#include <stdexcept>
#include <string>
#include <vector>

#include <lapilli/sqlite.hpp>
#include <portus/db.hpp>

namespace gn::data_migration {

class DataMigrationError : public std::runtime_error {
public:
	using std::runtime_error::runtime_error;
};

struct TableResult {
	std::string table;
	std::int64_t source_rows = 0;
	std::int64_t target_rows = 0;
};

struct DataMigrationResult {
	std::vector<TableResult> tables;	//移した順
	std::int64_t unfinished_runs = 0;	//終わりの記録が無い取り込みの run。そのまま移す (片付ける処理はどちらの版にも無い)
};

//元の版と表・列の形を確かめる。違えば DataMigrationError (先の DB に触る前に呼ぶ)
void require_migratable_source(lapilli::sqlite::Database& source);

//target にはマイグレーションが当たっていること
DataMigrationResult migrate_data(lapilli::sqlite::Database& source, portus::DbPool& target);

}
