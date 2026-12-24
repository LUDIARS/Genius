// Domain: cards-store
//cards/card_revision_repository の SQLite 版のテスト。ケースは card_revision_repository_cases.inc
#include <lapilli/sqlite.hpp>

#include "cards/card_repository.hpp"
#include "cards/card_revision_repository.hpp"
#include "migrated_db.hpp"

namespace {

struct Fixture {
	lapilli::sqlite::Database database = gn::test::migrated_database();
	gn::cards::CardRepository cards(gn::cards::CardRepositoryOptions options) { return gn::cards::CardRepository(database, std::move(options)); }
	gn::cards::CardRevisionRepository revisions(gn::cards::CardRevisionRepositoryOptions options) {
		return gn::cards::CardRevisionRepository(database, std::move(options));
	}
};

}

#include "card_revision_repository_cases.inc"

GN_TEST_MAIN()
