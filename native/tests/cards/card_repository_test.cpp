// Domain: cards-store
//test/cards-repository.test.ts の移植 (SQLite 版)。ケースは card_repository_cases.inc
#include <string>

#include <lapilli/sqlite.hpp>

#include "cards/card_repository.hpp"
#include "migrated_db.hpp"

namespace {

//TS の beforeEach: 連番の id と、呼ぶたびに進む時計
struct Fixture {
	lapilli::sqlite::Database database = gn::test::migrated_database();
	int id = 0;
	std::int64_t now = 100;
	gn::cards::CardRepository repository{ database, { [this] { return "card-" + std::to_string(++id); }, [this] { return ++now; } } };

	std::string raw_tags(const std::string& card_id) {
		auto statement = database.prepare("SELECT tags FROM clone_cards WHERE id = ?");
		statement.bind_all(card_id);
		return statement.first([](const lapilli::sqlite::Statement& row) { return row.column_text(0); }).value();
	}
};

}

#include "card_repository_cases.inc"

GN_TEST_MAIN()
