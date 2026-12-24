// Domain: persistence-schema
#include "db/database.hpp"

#include <filesystem>

#include "db/sqlite_vec.hpp"

namespace gn::db {

namespace {

constexpr const char* kMemoryFilename = ":memory:";

bool is_memory(const std::string& filename) {
	return filename == kMemoryFilename;
}

//Node 版の ensureDatabaseDirectory。"file:" の URI は C++ 版では受けない (lapilli は path を URI として解釈しない)
void ensure_database_directory(const std::string& filename) {
	if (is_memory(filename)) return;
	const auto parent = std::filesystem::path(filename).parent_path();
	if (!parent.empty()) std::filesystem::create_directories(parent);
}

}

std::string database_filename(const std::string& data_dir) {
	return (std::filesystem::path(data_dir) / "genius.db").string();
}

lapilli::sqlite::Database open_database(const std::string& filename, const OpenDatabaseOptions& options) {
	ensure_sqlite_vec_registered();
	if (!options.readonly) ensure_database_directory(filename);

	lapilli::sqlite::OpenOptions open;
	open.read_only = options.readonly;
	//better-sqlite3 は fileMustExist でなければ無いファイルを作る (読み取り専用のときは作らない)
	open.create = !options.readonly && !options.file_must_exist;
	open.busy_timeout_ms = 5000;
	open.foreign_keys = true;
	//Node 版は書き込み可なら journal_mode = WAL を指示する。":memory:" は WAL にならない (SQLite は "memory" を返す) ので
	//指示しない。lapilli は WAL を指示して WAL にならなければ失敗にする (黙って別のモードで続けない)
	open.wal = !options.readonly && !is_memory(filename);
	return lapilli::sqlite::Database::open(filename, open);
}

}
