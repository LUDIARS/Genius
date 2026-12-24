// Domain: persistence-schema
#include "db/migrations/migration_support.hpp"

#include <algorithm>
#include <chrono>
#include <stdexcept>

namespace gn::db::migrations {

bool has_column(lapilli::sqlite::Database& database, std::string_view table, std::string_view column) {
	const auto columns = database.table_columns(table);
	return std::find(columns.begin(), columns.end(), column) != columns.end();
}

std::string sql_in_list(std::span<const std::string_view> values) {
	std::string out;
	for (const auto value : values) {
		//語彙は定数なので起きないはずだが、引用符が入れば SQL が壊れる。黙って通さずに止める
		if (value.empty() || value.find('\'') != std::string_view::npos) {
			throw std::logic_error("controlled vocabulary value cannot be placed in a CHECK list");
		}
		if (!out.empty()) out += ", ";
		out += '\'';
		out += value;
		out += '\'';
	}
	return out;
}

std::int64_t now_ms() {
	return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
}

}
