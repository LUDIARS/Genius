// Domain: persistence-schema
#pragma once
//Genius の DB (data/genius.db) を開く。src/db/database.ts の移植
//  - 開く前に sqlite-vec を登録する (Node 版の sqliteVec.load)
//  - foreign_keys = ON、busy_timeout = 5000、書き込み可なら journal_mode = WAL (Node 版と同じ)
//  - 書き込み可で開くときは親ディレクトリを作る
#include <string>

#include <lapilli/sqlite.hpp>

namespace gn::db {

struct OpenDatabaseOptions {
	bool readonly = false;
	bool file_must_exist = false;
};

//<dataDir>/genius.db
std::string database_filename(const std::string& data_dir);

//":memory:" も受ける (テスト用)。失敗は lapilli::sqlite::Error か std::filesystem::filesystem_error
lapilli::sqlite::Database open_database(const std::string& filename, const OpenDatabaseOptions& options = {});

}
