//cards/card_revision_repository の C++ 版のテスト (TS では API のテストの中で確かめている所を、ここで直接見る)
#include <string>
#include <vector>

#include "cards/card_repository.hpp"
#include "cards/card_revision_repository.hpp"
#include "check.hpp"
#include "domain/validation_error.hpp"
#include "migrated_db.hpp"

using gn::cards::CardRevisionRepository;

GN_TEST("records changed column names in insertion order even within one millisecond") {
	auto database = gn::test::migrated_database();
	gn::cards::CardRepository cards(database, { [] { return std::string("card-1"); }, [] { return std::int64_t{ 5 }; } });
	gn::domain::CreateCardInput in;
	in.domain = "work";
	in.visibility = "public";
	in.situation = "s";
	in.judgment = "j";
	in.rationale = "r";
	in.confidence = 1;
	in.source_ref = "memory:x";
	cards.create(in);

	int id = 0;
	//ULID の順と記録の順が逆になるよう、id を降順で振る
	CardRevisionRepository revisions(database, { [&id] { return "rev-" + std::to_string(9 - id++); }, [] { return std::int64_t{ 7 }; } });
	revisions.record("card-1", { "retiredAt" }, "ui");
	revisions.record("card-1", { "retiredAt", "judgment" }, "api");
	const auto listed = revisions.list_by_card("card-1");
	GN_CHECK_EQ(listed.size(), std::size_t{ 2 });
	GN_CHECK_EQ(listed[0].id, std::string("rev-9"));
	GN_CHECK((listed[1].changed_fields == std::vector<std::string>{ "retiredAt", "judgment" }));
	GN_CHECK_EQ(listed[1].changed_by, std::string("api"));
}

GN_TEST("rejects empty field lists, blank names and unknown origins") {
	auto database = gn::test::migrated_database();
	CardRevisionRepository revisions(database);
	GN_CHECK_THROWS_WITH(revisions.record("card-1", {}, "ui"), std::invalid_argument, "changedFields must not be empty");
	GN_CHECK_THROWS_WITH(revisions.record("card-1", { " " }, "ui"), std::invalid_argument, "empty names");
	GN_CHECK_THROWS_WITH(revisions.record("card-1", { "judgment" }, "mcp"), gn::domain::ValidationError, "changedBy");
}

GN_TEST_MAIN()
