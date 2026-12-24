// Domain: persistence-schema
#pragma once
//sqlite-vec (vec0 仮想テーブル・vec_distance_cosine など) を、このプロセスで開く SQLite の接続すべてに登録する。
//Node 版は接続ごとに sqliteVec.load(database) で動的に読み込んでいた。C++ 版は静的にリンクした拡張を
//sqlite3_auto_extension で登録するので、拡張の動的読み込みの口 (load_extension) を持たない
#include <string>

#include <lapilli/sqlite.hpp>

namespace gn::db {

//何度呼んでもよい (登録は 1 回だけ)。登録に失敗したら std::runtime_error (黙って vec0 無しで続けない)
void ensure_sqlite_vec_registered();

//接続で使える sqlite-vec の版 ("v0.1.9" など)。拡張が登録されていなければ lapilli::sqlite::Error
std::string sqlite_vec_version(lapilli::sqlite::Database& database);

}
