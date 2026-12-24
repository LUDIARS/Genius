// Domain: persistence-schema
#include "db/sqlite_vec.hpp"

#include <mutex>
#include <stdexcept>

#include <sqlite-vec.h>
#include <sqlite3.h>

namespace gn::db {

namespace {

//sqlite3_auto_extension は void(*)(void) を受けるが、SQLite はそれを拡張の入口の型で呼ぶ (SQLite の文書どおりの使い方)。
//関数ポインタ同士の変換は reinterpret_cast でしか書けないので、ここ 1 か所に閉じ込める
using AutoExtensionEntry = void (*)();

AutoExtensionEntry vec_entry() {
	// NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast): SQLite の sqlite3_auto_extension が入口をこの型で受け取る (§C2.5)
	return reinterpret_cast<AutoExtensionEntry>(&sqlite3_vec_init);
}

}

void ensure_sqlite_vec_registered() {
	static std::once_flag once;
	static int result = SQLITE_OK;
	std::call_once(once, [] { result = sqlite3_auto_extension(vec_entry()); });
	if (result != SQLITE_OK) {
		throw std::runtime_error(std::string("sqlite-vec could not be registered: ") + sqlite3_errstr(result));
	}
}

std::string sqlite_vec_version(lapilli::sqlite::Database& database) {
	auto statement = database.prepare("SELECT vec_version()");
	auto version = statement.first([](const lapilli::sqlite::Statement& row) { return row.column_text(0); });
	if (!version) throw std::runtime_error("vec_version() returned no row");
	return *version;
}

}
