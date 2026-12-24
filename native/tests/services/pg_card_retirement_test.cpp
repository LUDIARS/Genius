// Domain: cards-store
//test/services/card-retirement.test.ts の移植 (PostgreSQL 版、W4b-4)。ケース名は TS の it('…') と同じ
#include <string>
#include <vector>

#include "check.hpp"
#include "services/card_service_fixture.hpp"

using namespace gn;
using test::CardServiceFixture;
using test::retired_patch;

namespace {

domain::CreateCardInput card_input(const std::string& source_ref = "memory:retire.md#card-001") {
	domain::CreateCardInput in;
	in.domain = "work";
	in.visibility = "public";
	in.situation = "When a stored judgment turns out to be obsolete";
	in.judgment = "Retire it instead of deleting it";
	in.rationale = "History stays auditable";
	in.tags = { "fixture" };
	in.confidence = 0.9;
	in.source_ref = source_ref;
	in.source_tier = 1;
	return in;
}

}

GN_TEST("stores a retirement timestamp and clears it again") {
	CardServiceFixture f;
	const auto card = f.service.save_with_embedding(card_input());
	GN_CHECK(!card.retired_at);

	const auto retired = f.service.patch(card.id, retired_patch(true), "ui");
	GN_CHECK(retired && retired->retired_at);
	GN_CHECK(f.cards.require_by_id(card.id).retired_at == retired->retired_at);
	//もう一度退役させても、最初の時刻のまま
	const auto again = f.service.patch(card.id, retired_patch(true), "ui");
	GN_CHECK(again && again->retired_at == retired->retired_at);

	const auto reactivated = f.service.patch(card.id, retired_patch(false), "ui");
	GN_CHECK(reactivated && !reactivated->retired_at);
}

GN_TEST("hides a retired card from every active-set reader and brings it back on reactivation") {
	CardServiceFixture f;
	const auto card = f.service.save_with_embedding(card_input());
	const std::vector<std::string> only_card{ card.id };

	(void)f.service.patch(card.id, retired_patch(true), "ui");

	GN_CHECK(f.cards.list().empty());
	GN_CHECK_EQ(f.cards.count(), std::int64_t{ 0 });
	GN_CHECK(f.vectors.search(test::unit_vector(), 5).empty());
	GN_CHECK(f.query_port.search(test::unit_vector(), test::limit_of(5)).empty());
	GN_CHECK(f.stats.export_public().empty());

	(void)f.service.patch(card.id, retired_patch(false), "ui");

	GN_CHECK(test::ids_of(f.cards.list()) == only_card);
	GN_CHECK_EQ(f.cards.count(), std::int64_t{ 1 });
	const auto matches = f.vectors.search(test::unit_vector(), 5);
	GN_CHECK(matches.size() == 1 && matches[0].card.id == card.id);
	const auto candidates = f.query_port.search(test::unit_vector(), test::limit_of(5));
	GN_CHECK(candidates.size() == 1 && candidates[0].card.id == card.id);
	GN_CHECK_EQ(f.stats.export_public().size(), std::size_t{ 1 });
}

GN_TEST("lists a retired card only when includeRetired is requested") {
	CardServiceFixture f;
	const auto active = f.service.save_with_embedding(card_input());
	const auto retired = f.service.save_with_embedding(card_input("memory:retire.md#card-002"));
	(void)f.service.patch(retired.id, retired_patch(true), "ui");

	const std::vector<std::string> only_active{ active.id };
	const std::vector<std::string> both{ active.id, retired.id };
	GN_CHECK(test::ids_of(f.cards.list()) == only_active);
	cards::CardListFilters filters;
	filters.include_retired = true;
	GN_CHECK(test::sorted(test::ids_of(f.cards.list(filters))) == test::sorted(both));
	GN_CHECK_EQ(f.cards.count(), std::int64_t{ 1 });
	cards::CardCountOptions options;
	options.include_retired = true;
	GN_CHECK_EQ(f.cards.count(options), std::int64_t{ 2 });
}

GN_TEST("stops matching a retired card as a distillation duplicate") {
	CardServiceFixture f;
	const auto stored = f.service.save_with_embedding(card_input());

	const auto duplicate = f.gateway.find_duplicate(stored, 0.9);
	GN_CHECK(duplicate && duplicate->id == stored.id);

	(void)f.service.patch(stored.id, retired_patch(true), "ui");

	GN_CHECK(!f.gateway.find_duplicate(stored, 0.9));
}

GN_TEST("counts retired cards separately from superseded ones in stats") {
	CardServiceFixture f;
	const auto replacement = f.service.save_with_embedding(card_input());
	const auto superseded = f.service.save_with_embedding(card_input("memory:retire.md#card-002"));
	const auto retired = f.service.save_with_embedding(card_input("memory:retire.md#card-003"));
	f.service.mark_superseded(superseded.id, replacement.id);
	(void)f.service.patch(retired.id, retired_patch(true), "ui");

	const auto snapshot = f.stats.get();

	GN_CHECK_EQ(snapshot.total, std::int64_t{ 3 });
	GN_CHECK_EQ(snapshot.superseded, std::int64_t{ 1 });
	GN_CHECK_EQ(snapshot.retired, std::int64_t{ 1 });
	GN_CHECK_EQ(snapshot.active, std::int64_t{ 1 });
}

GN_TEST("records the retirement in the revision trail as a column name only") {
	CardServiceFixture f;
	const auto card = f.service.save_with_embedding(card_input());

	(void)f.service.patch(card.id, retired_patch(true), "ui");
	(void)f.service.patch(card.id, retired_patch(false), "cli");

	const auto revisions = f.service.list_revisions(card.id);
	const std::vector<std::string> retired_only{ "retired_at" };
	GN_CHECK_EQ(revisions.size(), std::size_t{ 2 });
	GN_CHECK(revisions[0].changed_fields == retired_only);
	GN_CHECK(revisions[1].changed_fields == retired_only);
	GN_CHECK_EQ(revisions[0].changed_by, std::string("ui"));
	GN_CHECK_EQ(revisions[1].changed_by, std::string("cli"));
}

GN_TEST("keeps retirement and supersede independent") {
	CardServiceFixture f;
	const auto replacement = f.service.save_with_embedding(card_input());
	const auto card = f.service.save_with_embedding(card_input("memory:retire.md#card-002"));

	//先に退役、後から置き換え。どちらも相手を妨げない
	(void)f.service.patch(card.id, retired_patch(true), "ui");
	f.service.mark_superseded(card.id, replacement.id);
	const auto both = f.cards.require_by_id(card.id);
	GN_CHECK(both.superseded_by == replacement.id);
	GN_CHECK(both.retired_at.has_value());

	//退役だけを解いても置き換えのつながりは残り、そのために active には戻らない
	(void)f.service.patch(card.id, retired_patch(false), "ui");
	const auto still_superseded = f.cards.require_by_id(card.id);
	GN_CHECK(!still_superseded.retired_at);
	GN_CHECK(still_superseded.superseded_by == replacement.id);
	const std::vector<std::string> only_replacement{ replacement.id };
	GN_CHECK(test::ids_of(f.cards.list()) == only_replacement);
	cards::CardListFilters with_retired;
	with_retired.include_retired = true;
	GN_CHECK(test::ids_of(f.cards.list(with_retired)) == only_replacement);
	cards::CardListFilters with_superseded;
	with_superseded.include_superseded = true;
	const std::vector<std::string> all{ card.id, replacement.id };
	GN_CHECK(test::sorted(test::ids_of(f.cards.list(with_superseded))) == test::sorted(all));
}

GN_TEST_MAIN()
