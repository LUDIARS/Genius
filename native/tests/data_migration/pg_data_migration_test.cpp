// Domain: data-migration
//genius migrate-data の断り方と取り消し、区切って送る量、順番 (Node 版が作った DB での突き合わせは node_compat_test.cpp)
#include <filesystem>
#include <memory>
#include <random>
#include <sstream>
#include <string>
#include <vector>

#include "check.hpp"
#include "commands/migrate_data_command.hpp"
#include "data_migration/data_migration.hpp"
#include "data_migration/table_specs.hpp"
#include "database_url_env.hpp"
#include "db/database.hpp"
#include "db/migrate.hpp"
#include "pg/migrate.hpp"
#include "pg/values.hpp"
#include "pg_test_database.hpp"

using namespace gn;

namespace {

//使い捨てのフォルダに、版 13 の SQLite の DB を作る
struct SourceDatabase {
	std::filesystem::path directory;
	std::string filename;
	std::unique_ptr<lapilli::sqlite::Database> database;

	SourceDatabase() {
		std::random_device device;
		directory = std::filesystem::temp_directory_path() / ("genius-data-migration-" + std::to_string(device()) + std::to_string(device()));
		filename = (directory / "genius.db").string();
		database = std::make_unique<lapilli::sqlite::Database>(db::open_database(filename));
		(void)db::run_migrations(*database);
	}
	~SourceDatabase() {
		database.reset();
		std::error_code ignored;
		std::filesystem::remove_all(directory, ignored);
	}
	SourceDatabase(const SourceDatabase&) = delete;
	SourceDatabase& operator=(const SourceDatabase&) = delete;

	void card(const std::string& id, const std::string& judgment = "j") {
		database->prepare("INSERT INTO clone_cards(id, domain, visibility, situation, judgment, rationale, tags, source_ref, source_tier, confidence,"
			" created_at, updated_at) VALUES (?, 'work', 'public', 's', ?, 'r', '[]', ?, 1, 0.5, 1, 1)").bind_all(id, judgment, "ref:" + id).run();
	}
	void revision(const std::string& id, const std::string& card_id = "a") {
		database->prepare("INSERT INTO clone_card_revisions(id, card_id, changed_fields, changed_by, changed_at) VALUES (?, ?, '[]', 'ui', 7)")
			.bind_all(id, card_id).run();
	}
};

struct Outcome {
	int code = 0;
	std::string out;
	std::string err;
};

Outcome migrate(const std::string& database_url, const std::vector<std::string>& args) {
	const test::DatabaseUrl url(database_url);
	std::ostringstream out;
	std::ostringstream err;
	const int code = commands::run_migrate_data_command(args, out, err);
	return { code, out.str(), err.str() };
}

//1 要素ずつ足す (GCC 15 の TSan ビルドは、初期化子の並びから作る一時の vector に誤った警告を出す)
std::vector<std::string> from_args(const std::string& filename) {
	std::vector<std::string> args;
	args.emplace_back("--from");
	args.push_back(filename);
	return args;
}

Outcome migrate(const test::TestSchema& schema, const SourceDatabase& source) { return migrate(schema.url(), from_args(source.filename)); }

std::int64_t count(pg::Session& session, const std::string& table) {
	const auto rows = session.query("SELECT count(*) FROM " + table);
	return pg::required_int(rows.at(0), 0, "count");
}

void check_failed(const Outcome& outcome, const std::string& reason) {
	GN_CHECK_EQ(outcome.code, 1);
	GN_CHECK_EQ(outcome.out, std::string());
	if (!outcome.err.starts_with("Genius data migration failed: ") || outcome.err.find(reason) == std::string::npos) {
		throw test::Failure("unexpected failure text: " + outcome.err);
	}
}

//データが 1 行も残っておらず、カテゴリの初期の語彙も消えていない
void check_untouched(const test::TestSchema& schema) {
	const auto pool = schema.pool({ .capacity = 1 });
	pg::Session session(*pool);
	for (const auto& table : data_migration::table_specs()) {
		GN_CHECK_EQ(count(session, std::string(table.name)), table.name == data_migration::CATEGORY_TABLE ? 9 : 0);
	}
}

}

GN_TEST("copies an almost empty database, prints one JSON line and refuses to run twice") {
	SourceDatabase source;
	source.card("a", "本文は出さない");
	test::TestSchema schema;
	const auto first = migrate(schema, source);
	GN_CHECK_EQ(first.err, std::string());
	GN_CHECK_EQ(first.code, 0);
	GN_CHECK(first.out.starts_with("{\"database\":\"postgresql\",\"appliedMigrations\":[13,14,15,16,17,18,19],\"unfinishedRuns\":0,\"tables\":["
		"{\"table\":\"card_categories\",\"source\":9,\"target\":9},{\"table\":\"clone_cards\",\"source\":1,\"target\":1},"));
	GN_CHECK(first.out.ends_with("}]}\n"));
	GN_CHECK(first.out.find("本文") == std::string::npos);
	check_failed(migrate(schema, source), "already has data (clone_cards)");
}

GN_TEST("replaces the seeded categories with the ones of the source") {
	SourceDatabase source;
	source.database->exec("DELETE FROM card_categories WHERE name <> 'review'; UPDATE card_categories SET description = 'changed', created_at = 3");
	test::TestSchema schema;
	GN_CHECK_EQ(migrate(schema, source).code, 0);
	const auto pool = schema.pool({ .capacity = 1 });
	pg::Session session(*pool);
	const auto rows = session.query("SELECT name || ':' || description || ':' || created_at FROM card_categories");
	GN_CHECK_EQ(rows.size(), std::size_t{ 1 });
	GN_CHECK_EQ(pg::required_text(rows[0], 0, "category"), std::string("review:changed:3"));
}

GN_TEST("splits large tables into several statements and keeps the insertion order") {
	SourceDatabase source;
	const std::string large(700'000, '"');	//配列の綴りでは倍になり、1 文に 1 行しか入らない
	for (const char* id : { "c", "a", "b" }) source.card(id, id == std::string("a") ? std::string(400'000, '\\') : large.substr(0, 450'000));
	source.database->exec("BEGIN");
	for (int i = 0; i < 2500; ++i) source.revision(std::to_string(9999 - i));
	source.database->exec("COMMIT");
	test::TestSchema schema;
	const auto outcome = migrate(schema, source);
	GN_CHECK_EQ(outcome.err, std::string());
	const auto pool = schema.pool({ .capacity = 1 });
	pg::Session session(*pool);
	const auto rows = session.query("SELECT count(*) FROM (SELECT id, 10000 - row_number() OVER (ORDER BY seq) AS expected FROM clone_card_revisions) r WHERE id::bigint = expected");
	GN_CHECK_EQ(pg::required_int(rows.at(0), 0, "count"), 2500);
}

GN_TEST("a value too large for one statement is refused by name, and nothing is left") {
	SourceDatabase source;
	source.card("a");
	source.card("b", std::string(1'100'000, 'x'));
	test::TestSchema schema;
	check_failed(migrate(schema, source), "clone_cards.judgment in row 2 is too large to send");
	check_untouched(schema);
}

GN_TEST("values PostgreSQL cannot hold as they are stop the copy instead of being changed") {
	{
		SourceDatabase source;
		source.card("a", std::string("x\0y", 3));
		test::TestSchema schema;
		check_failed(migrate(schema, source), "clone_cards.judgment in row 1 contains a NUL character");
		check_untouched(schema);
	}
	{
		SourceDatabase source;
		source.card("a");
		source.database->exec("UPDATE clone_cards SET updated_at = 1.5");
		test::TestSchema schema;
		check_failed(migrate(schema, source), "clone_cards.updated_at in row 1 holds an unexpected real value");
	}
	{
		SourceDatabase source;
		source.database->exec("PRAGMA foreign_keys = OFF; INSERT INTO question_targets(id, question_id, target_kind, target_id) VALUES ('t', 'q', 'card', x'00ff')");
		test::TestSchema schema;
		check_failed(migrate(schema, source), "question_targets.target_id in row 1 holds an unexpected blob value");
	}
}

GN_TEST("a row the target refuses names the table and the constraint, and nothing is left") {
	SourceDatabase source;
	source.card("a");
	//SQLite の側では外部キーの検査を切れば残せる、相手の無い回答
	source.database->exec("PRAGMA foreign_keys = OFF; INSERT INTO question_answers(id, question_id, text, answered_via, created_at)"
		" VALUES ('x', 'gone', 'secret text', 'ui', 1)");
	test::TestSchema schema;
	const auto outcome = migrate(schema, source);
	check_failed(outcome, "could not write question_answers (rows 1-1): PostgreSQL statement rejected (SQLSTATE 23503");
	GN_CHECK(outcome.err.find("secret") == std::string::npos);
	check_untouched(schema);
}

GN_TEST("a difference after copying rolls everything back") {
	SourceDatabase source;
	source.card("a");
	source.card("b");
	test::TestSchema schema;
	{
		const auto pool = schema.pool({ .capacity = 1 });
		(void)pg::run_pg_migrations(*pool);
		pg::Session session(*pool);
		session.execute("CREATE FUNCTION tamper() RETURNS trigger LANGUAGE plpgsql AS $$ BEGIN IF NEW.id = 'b' THEN NEW.confidence = 0.25; END IF; RETURN NEW; END $$");
		session.execute("CREATE TRIGGER tamper BEFORE INSERT ON clone_cards FOR EACH ROW EXECUTE FUNCTION tamper()");
	}
	check_failed(migrate(schema, source), "clone_cards does not match after copying: 2 rows read, 2 rows written, 1 rows differ");
	check_untouched(schema);
}

GN_TEST("a source of another version or shape is refused before the target is touched") {
	test::TestSchema schema;
	const auto check_no_schema = [&] {
		const auto pool = schema.pool({ .capacity = 1 });
		pg::Session session(*pool);
		const auto rows = session.query("SELECT to_regclass('schema_migrations') IS NULL");
		GN_CHECK(pg::required_bool(rows.at(0), 0, "missing"));
	};
	{
		SourceDatabase source;
		source.database->exec("DELETE FROM schema_migrations WHERE version = 13");
		check_failed(migrate(schema, source), "schema version 12, expected 13");
	}
	{
		SourceDatabase source;
		source.database->exec("CREATE TABLE notes_by_hand(x)");
		check_failed(migrate(schema, source), "a table this tool does not know: notes_by_hand");
	}
	{
		SourceDatabase source;
		source.database->exec("ALTER TABLE query_log ADD COLUMN extra TEXT");
		check_failed(migrate(schema, source), "query_log does not have the expected columns");
	}
	check_no_schema();
}

GN_TEST("usage mistakes and a missing source are failures") {
	std::vector<std::string> args;
	check_failed(migrate("", args), "migrate-data needs --from <genius.db>");
	args.emplace_back("--from");
	check_failed(migrate("", args), "--from");
	check_failed(migrate("", from_args("/no/such/genius.db")), "unable to open");
	SourceDatabase source;
	check_failed(migrate("", from_args(source.filename)), "GENIUS_DATABASE_URL is not set");
}

GN_TEST_MAIN()
