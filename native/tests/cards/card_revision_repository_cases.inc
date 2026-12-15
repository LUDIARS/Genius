//cards/card_revision_repository のテストのケース (TS では API のテストの中で確かめている所を、ここで直接見る)。
//SQLite 版と PostgreSQL 版が同じケースを通す。読み込む側が先に Fixture を定義する:
//cards({ id_factory, clock }) と revisions({ id_factory, clock }) が、同じ DB の上の repository を返す
#include <string>
#include <vector>

#include "check.hpp"
#include "domain/validation_error.hpp"

GN_TEST("records changed column names in insertion order even within one millisecond") {
	Fixture f;
	auto cards = f.cards({ [] { return std::string("card-1"); }, [] { return std::int64_t{ 5 }; } });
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
	auto revisions = f.revisions({ [&id] { return "rev-" + std::to_string(9 - id++); }, [] { return std::int64_t{ 7 }; } });
	revisions.record("card-1", { "retiredAt" }, "ui");
	revisions.record("card-1", { "retiredAt", "judgment" }, "api");
	const auto listed = revisions.list_by_card("card-1");
	GN_CHECK_EQ(listed.size(), std::size_t{ 2 });
	GN_CHECK_EQ(listed[0].id, std::string("rev-9"));
	GN_CHECK((listed[1].changed_fields == std::vector<std::string>{ "retiredAt", "judgment" }));
	GN_CHECK_EQ(listed[1].changed_by, std::string("api"));
}

GN_TEST("rejects empty field lists, blank names and unknown origins") {
	Fixture f;
	auto revisions = f.revisions({});
	GN_CHECK_THROWS_WITH(revisions.record("card-1", {}, "ui"), std::invalid_argument, "changedFields must not be empty");
	GN_CHECK_THROWS_WITH(revisions.record("card-1", { " " }, "ui"), std::invalid_argument, "empty names");
	GN_CHECK_THROWS_WITH(revisions.record("card-1", { "judgment" }, "mcp"), gn::domain::ValidationError, "changedBy");
}
