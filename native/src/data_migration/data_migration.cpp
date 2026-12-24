// Domain: data-migration
#include "data_migration/data_migration.hpp"

#include <algorithm>
#include <chrono>
#include <iterator>
#include <optional>

#include <portus/crypto.hpp>

#include "data_migration/row_encoding.hpp"
#include "data_migration/table_specs.hpp"
#include "pg/session.hpp"
#include "pg/values.hpp"

namespace gn::data_migration {
namespace {

constexpr std::chrono::minutes STATEMENT_BUDGET{ 10 };
//1 列 = 1 つの配列の引数。Portus の 1 値の上限 (1 MiB) に収まる所で区切る
constexpr std::size_t MAX_ARRAY_BYTES = portus::db_max_value_bytes;
//1 文の引数の合計にも上限 (db_max_result_bytes) がある。長い列がいくつも並ぶ表で超えないように、その半分で区切る
constexpr std::size_t MAX_BATCH_BYTES = portus::db_max_result_bytes / 2;
constexpr std::size_t MAX_BATCH_ROWS = 1000;

std::string quoted(std::string_view identifier) { return "\"" + std::string(identifier) + "\""; }

std::string place(const TableSpec& table, const ColumnSpec& column) { return std::string(table.name) + "." + std::string(column.name); }

std::vector<std::string> source_tables(lapilli::sqlite::Database& source) {
	std::vector<std::string> names;
	auto statement = source.prepare("SELECT name FROM sqlite_master WHERE type = 'table' ORDER BY name");
	statement.for_each([&](const lapilli::sqlite::Statement& row) { names.push_back(row.column_text(0)); });
	return names;
}

//移す一覧に無くてよい表: SQLite と sqlite-vec の内側の表と、版の記録
bool internal_table(const std::string& name) {
	return name.starts_with("sqlite_") || name.starts_with("clone_vec_") || name == "schema_migrations";
}

std::optional<EncodedValue> read_value(const lapilli::sqlite::Statement& row, int index, const std::string& type, ColumnKind kind) {
	if (type == "null") return std::nullopt;
	const auto require = [&](bool matches) {
		if (!matches) throw std::invalid_argument("holds an unexpected " + type + " value");
	};
	switch (kind) {
	case ColumnKind::text:
		require(type == "text");
		return encode_text(row.column_text(index));
	case ColumnKind::integer:
		require(type == "integer");
		return encode_integer(row.column_int64(index));
	case ColumnKind::real:
		require(type == "real" || type == "integer");
		return encode_real(row.column_double(index));
	case ColumnKind::blob:
		require(type == "blob");
		return encode_blob(row.column_blob(index));
	case ColumnKind::vector:
		require(type == "blob");
		return encode_vector_blob(row.column_blob(index));
	}
	throw std::logic_error("unknown column kind");
}

//c は配列から出した text の列
std::string from_text(const std::string& column, ColumnKind kind) {
	switch (kind) {
	case ColumnKind::text: return column;
	case ColumnKind::integer: return column + "::bigint";
	case ColumnKind::real: return column + "::double precision";
	case ColumnKind::blob: return "decode(" + column + ", 'hex')";
	case ColumnKind::vector: return column + "::vector";
	}
	throw std::logic_error("unknown column kind");
}

std::string wire_sql(const std::string& column, ColumnKind kind) {
	switch (kind) {
	case ColumnKind::text: return "convert_to(" + column + ", 'UTF8')";
	case ColumnKind::integer: return "int8send(" + column + "::bigint)";
	case ColumnKind::real: return "float8send(" + column + ")";
	case ColumnKind::blob: return column;
	case ColumnKind::vector: return "vector_send(" + column + ")";
	}
	throw std::logic_error("unknown column kind");
}

std::string insert_sql(const TableSpec& table) {
	std::string names, values, arrays, aliases;
	for (std::size_t i = 0; i < table.columns.size(); ++i) {
		const std::string number = std::to_string(i + 1);
		const std::string separator = i == 0 ? "" : ", ";
		names += separator + quoted(table.columns[i].name);
		values += separator + from_text("r.c" + number, table.columns[i].kind);
		arrays += separator + "$" + number + "::text[]";
		aliases += separator + "c" + number;
	}
	return "INSERT INTO " + quoted(table.name) + "(" + names + ")\nSELECT " + values + "\n  FROM unnest(" + arrays + ") WITH ORDINALITY AS r("
		+ aliases + ", ordinal)\n ORDER BY r.ordinal";
}

//1 行を row_encoding と同じバイト列にして sha256 を取る
std::string digest_sql(const TableSpec& table) {
	std::string row;
	const auto append = [&](const std::string& part) { row += (row.empty() ? "" : " || ") + part; };
	const auto field = [](const std::string& wire) { return "'\\x01'::bytea || int4send(octet_length(" + wire + ")) || " + wire; };
	if (table.insertion_order) append(field("int8send(row_number() OVER (ORDER BY seq))"));
	for (const auto& column : table.columns) {
		const std::string name = quoted(column.name);
		append("CASE WHEN " + name + " IS NULL THEN '\\x00'::bytea ELSE " + field(wire_sql(name, column.kind)) + " END");
	}
	return "SELECT encode(sha256(" + row + "), 'hex') FROM " + quoted(table.name);
}

class TableCopy {
public:
	TableCopy(lapilli::sqlite::Database& source, pg::Session& target, const TableSpec& table)
		: source_(source), target_(target), table_(table), insert_(insert_sql(table)), arrays_(table.columns.size()) {}

	//元の全部の行を入れ、行ごとの sha256 (16 進) を返す
	std::vector<std::string> run() {
		std::string select = "SELECT ";
		for (std::size_t i = 0; i < table_.columns.size(); ++i) {
			const std::string name = quoted(table_.columns[i].name);
			select += (i == 0 ? "" : ", ") + name + ", typeof(" + name + ")";
		}
		select += " FROM " + quoted(table_.name);
		if (table_.insertion_order) select += " ORDER BY rowid";
		auto statement = source_.prepare(select);
		statement.for_each([&](const lapilli::sqlite::Statement& row) { add(row); });
		flush();
		return std::move(digests_);
	}

private:
	void add(const lapilli::sqlite::Statement& row) {
		std::string wire;
		if (table_.insertion_order) append_ordinal(wire, static_cast<std::int64_t>(digests_.size()) + 1);
		std::vector<std::string> elements(table_.columns.size());
		bool fits = rows_ < MAX_BATCH_ROWS;
		std::size_t row_bytes = 0;
		for (std::size_t i = 0; i < table_.columns.size(); ++i) {
			const ColumnSpec& column = table_.columns[i];
			const int index = static_cast<int>(i) * 2;
			std::optional<EncodedValue> value;
			try {
				value = read_value(row, index, row.column_text(index + 1), column.kind);
			} catch (const std::exception& error) {
				throw DataMigrationError(place(table_, column) + " in row " + std::to_string(digests_.size() + 1) + " " + error.what());
			}
			append_wire(wire, value);
			append_array_element(elements[i], value);
			if (elements[i].size() + 1 > MAX_ARRAY_BYTES) {
				throw DataMigrationError(place(table_, column) + " in row " + std::to_string(digests_.size() + 1) + " is too large to send");
			}
			//elements は "{" から始まる 1 要素の綴り。続きに足すと "{" が "," に変わるだけで長さは同じ。閉じる "}" の 1 バイトを見込む
			fits = fits && arrays_[i].size() + elements[i].size() + 1 <= MAX_ARRAY_BYTES;
			row_bytes += elements[i].size();
		}
		if (!fits || batch_bytes_ + row_bytes > MAX_BATCH_BYTES) flush();
		for (std::size_t i = 0; i < elements.size(); ++i) {
			if (!arrays_[i].empty()) elements[i].front() = ',';
			arrays_[i] += elements[i];
		}
		++rows_;
		batch_bytes_ += row_bytes;
		digests_.push_back(portus::hex(portus::sha256(wire)));
	}

	void flush() {
		if (rows_ == 0) return;
		pg::Params params;
		for (auto& array : arrays_) {
			array += '}';
			params.text(std::move(array));
			array.clear();
		}
		try {
			target_.execute(insert_, params.views());
		} catch (const std::exception& error) {
			throw DataMigrationError("could not write " + std::string(table_.name) + " (rows " + std::to_string(digests_.size() - rows_ + 1) + "-"
				+ std::to_string(digests_.size()) + "): " + error.what());
		}
		rows_ = 0;
		batch_bytes_ = 0;
	}

	lapilli::sqlite::Database& source_;
	pg::Session& target_;
	const TableSpec& table_;
	const std::string insert_;
	std::vector<std::string> arrays_;
	std::size_t rows_ = 0;		//まだ送っていない行
	std::size_t batch_bytes_ = 0;
	std::vector<std::string> digests_;
};

std::vector<std::string> target_digests(pg::Session& target, const TableSpec& table) {
	std::vector<std::string> digests;
	target.execute("DECLARE gn_data_migration NO SCROLL CURSOR FOR " + digest_sql(table));
	while (true) {
		const auto rows = target.query("FETCH " + std::to_string(portus::db_max_rows) + " FROM gn_data_migration");
		if (rows.empty()) break;
		for (const auto& row : rows) digests.push_back(pg::required_text(row, 0, "digest"));
	}
	target.execute("CLOSE gn_data_migration");
	return digests;
}

//sorted になっている 2 つに共通でない行があるか、件数が違えば止める
void require_same(const TableSpec& table, std::vector<std::string>& source, std::vector<std::string>& target) {
	std::ranges::sort(source);
	std::ranges::sort(target);
	if (source == target) return;
	std::vector<std::string> missing;
	std::ranges::set_difference(source, target, std::back_inserter(missing));
	throw DataMigrationError(std::string(table.name) + " does not match after copying: " + std::to_string(source.size()) + " rows read, "
		+ std::to_string(target.size()) + " rows written, " + std::to_string(missing.size()) + " rows differ");
}

void require_empty_target(pg::Session& target) {
	std::string used;
	for (const auto& table : table_specs()) {
		if (table.name == CATEGORY_TABLE) continue;	//マイグレーションの入れた初期の語彙がある
		const auto rows = target.query("SELECT EXISTS (SELECT 1 FROM " + quoted(table.name) + ")");
		if (pg::required_bool(rows.at(0), 0, "exists")) used += (used.empty() ? "" : ", ") + std::string(table.name);
	}
	if (!used.empty()) throw DataMigrationError("the PostgreSQL database already has data (" + used + "); use an empty database");
}

}

void require_migratable_source(lapilli::sqlite::Database& source) {
	if (source.table_columns("schema_migrations").empty()) throw DataMigrationError("the source is not a Genius database (no schema_migrations)");
	std::vector<std::int64_t> versions;
	auto statement = source.prepare("SELECT version FROM schema_migrations ORDER BY version");
	statement.for_each([&](const lapilli::sqlite::Statement& row) { versions.push_back(row.column_int64(0)); });
	const std::int64_t latest = versions.empty() ? 0 : versions.back();
	if (latest != SOURCE_SCHEMA_VERSION || versions.size() != static_cast<std::size_t>(SOURCE_SCHEMA_VERSION)) {
		throw DataMigrationError("the source database is at schema version " + std::to_string(latest) + ", expected "
			+ std::to_string(SOURCE_SCHEMA_VERSION) + "; apply the Node version's migrations first");
	}

	for (const auto& table : table_specs()) {
		std::vector<std::string> expected;
		for (const auto& column : table.columns) expected.emplace_back(column.name);
		std::vector<std::string> actual = source.table_columns(table.name);
		std::ranges::sort(expected);
		std::ranges::sort(actual);
		if (actual != expected) throw DataMigrationError("the source table " + std::string(table.name) + " does not have the expected columns");
	}
	//知らない表を黙って置いていかない
	for (const auto& name : source_tables(source)) {
		const bool known = internal_table(name) || std::ranges::any_of(table_specs(), [&](const TableSpec& table) { return table.name == name; });
		if (!known) throw DataMigrationError("the source has a table this tool does not know: " + name);
	}
}

DataMigrationResult migrate_data(lapilli::sqlite::Database& source, portus::DbPool& target) {
	const lapilli::sqlite::Transaction snapshot(source, lapilli::sqlite::TransactionMode::deferred);
	require_migratable_source(source);

	pg::Session session(target, STATEMENT_BUDGET);
	return session.transaction([&] {
		//同じ先へ同時に流したもう 1 つと、動いているサーバの書き込みを終わるまで待たせる
		std::string names;
		for (const auto& table : table_specs()) names += (names.empty() ? "" : ", ") + quoted(table.name);
		session.execute("LOCK TABLE " + names + " IN SHARE ROW EXCLUSIVE MODE");
		require_empty_target(session);
		session.execute("DELETE FROM " + quoted(CATEGORY_TABLE));

		DataMigrationResult result;
		std::vector<std::vector<std::string>> copied;
		for (const auto& table : table_specs()) copied.push_back(TableCopy(source, session, table).run());
		//全部を入れ終えてから比べる (後の表の書き込みやトリガーが前の表を変えていないことまで見る)
		for (std::size_t i = 0; i < copied.size(); ++i) {
			const TableSpec& table = table_specs()[i];
			auto written = target_digests(session, table);
			require_same(table, copied[i], written);
			result.tables.push_back({ std::string(table.name), static_cast<std::int64_t>(copied[i].size()), static_cast<std::int64_t>(written.size()) });
		}
		const auto unfinished = session.query("SELECT count(*) FROM distill_runs WHERE finished_at IS NULL");
		result.unfinished_runs = pg::required_int(unfinished.at(0), 0, "count");
		return result;
	});
}

}
