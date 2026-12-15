//cards の repository のテストのケース (test/cards-repository.test.ts の移植、ケース名は TS の it('…') と同じ)。
//SQLite 版 (card_repository_test.cpp) と PostgreSQL 版 (pg_card_repository_test.cpp) が同じケースを通す。
//読み込む側が先に Fixture を定義する: repository (連番の id "card-N" と、引くたびに 1 進む時計) と raw_tags(id)
#include <string>
#include <vector>

#include "check.hpp"
#include "domain/validation_error.hpp"

using gn::cards::CardCountOptions;
using gn::cards::CardListFilters;
using gn::domain::CardPatch;
using gn::domain::CloneCard;
using gn::domain::CreateCardInput;

namespace {

CreateCardInput input() {
	CreateCardInput in;
	in.domain = "work";
	in.visibility = "public";
	in.situation = "A design has multiple viable choices";
	in.judgment = "Choose the explicit contract";
	in.rationale = "It keeps failures observable";
	in.tags = { "design", "failure" };
	in.confidence = 0.9;
	in.source_ref = "memory:fixture.md#decision";
	in.source_tier = 1;
	return in;
}

std::vector<std::string> ids_of(const std::vector<CloneCard>& cards) {
	std::vector<std::string> ids;
	for (const auto& card : cards) ids.push_back(card.id);
	return ids;
}

CardPatch retire(bool retired) {
	CardPatch patch;
	patch.retired = retired;
	return patch;
}

CardPatch supersede_with(const std::string& id) {
	CardPatch patch;
	patch.superseded_by = std::optional<std::string>(id);
	return patch;
}

}

GN_TEST("creates and maps a card without losing JSON tags") {
	Fixture f;
	auto in = input();
	in.decided_by = "  user-123  ";
	const auto created = f.repository.create(in);
	GN_CHECK(f.repository.get_by_id(created.id) == std::optional<CloneCard>(created));
	GN_CHECK(created.decided_by == std::optional<std::string>("user-123"));
	GN_CHECK_EQ(f.repository.count(), std::int64_t{ 1 });
}

GN_TEST("rejects an invalid decision author before writing") {
	Fixture f;
	auto in = input();
	in.decided_by = std::string(65, 'x');
	GN_CHECK_THROWS(f.repository.create(in));
	GN_CHECK_EQ(f.repository.count(), std::int64_t{ 0 });
}

GN_TEST("updates validated fields without deleting history") {
	Fixture f;
	const auto created = f.repository.create(input());
	CardPatch patch;
	patch.visibility = "sensitive";
	patch.rationale = "The source contains private context";
	const auto updated = f.repository.update(created.id, patch);
	GN_CHECK_EQ(updated.visibility, std::string("sensitive"));
	GN_CHECK(updated.rationale.find("private context") != std::string::npos);
	GN_CHECK_EQ(updated.created_at, created.created_at);
	GN_CHECK(updated.updated_at > created.updated_at);
	GN_CHECK_EQ(f.repository.count({ .include_superseded = true }), std::int64_t{ 1 });
}

GN_TEST("filters by quadrant, tag, text, and superseded state") {
	Fixture f;
	const auto current = f.repository.create(input());
	auto hobby_input = input();
	hobby_input.domain = "hobby";
	hobby_input.tags = { "game" };
	hobby_input.source_ref = "memory:game.md#decision";
	const auto hobby = f.repository.create(hobby_input);
	f.repository.update(current.id, supersede_with(hobby.id));

	CardListFilters work;
	work.domain = "work";
	GN_CHECK(f.repository.list(work).empty());
	CardListFilters game;
	game.tag = "game";
	const auto by_tag = f.repository.list(game);
	GN_CHECK_EQ(by_tag.size(), std::size_t{ 1 });
	GN_CHECK_EQ(by_tag[0].domain, std::string("hobby"));
	CardListFilters viable;
	viable.query = "viable";
	GN_CHECK_EQ(f.repository.list(viable).size(), std::size_t{ 1 });
	CardListFilters all;
	all.include_superseded = true;
	GN_CHECK_EQ(f.repository.list(all).size(), std::size_t{ 2 });
}

GN_TEST("excludes retired cards from list and count until they are requested") {
	Fixture f;
	const auto active = f.repository.create(input());
	auto retired_input = input();
	retired_input.source_ref = "memory:retired.md#decision";
	const auto retired = f.repository.create(retired_input);

	const auto stamped = f.repository.update(retired.id, retire(true));
	GN_CHECK(stamped.retired_at.has_value() && *stamped.retired_at > 0);
	GN_CHECK(ids_of(f.repository.list()) == std::vector<std::string>{ active.id });
	GN_CHECK_EQ(f.repository.count(), std::int64_t{ 1 });
	CardListFilters with_retired;
	with_retired.include_retired = true;
	GN_CHECK_EQ(f.repository.list(with_retired).size(), std::size_t{ 2 });
	GN_CHECK_EQ(f.repository.count({ .include_retired = true }), std::int64_t{ 2 });
	//置き換え済みと退役済みは別の絞り込み: 片方を求めても、もう片方で外れたものは出てこない
	CardListFilters with_superseded;
	with_superseded.include_superseded = true;
	GN_CHECK(ids_of(f.repository.list(with_superseded)) == std::vector<std::string>{ active.id });
}

GN_TEST("keeps the first retirement timestamp and clears it on reactivation") {
	Fixture f;
	const auto created = f.repository.create(input());
	const auto retired = f.repository.update(created.id, retire(true));
	const auto retired_again = f.repository.update(created.id, retire(true));
	const auto reactivated = f.repository.update(created.id, retire(false));
	GN_CHECK(retired_again.retired_at == retired.retired_at);
	GN_CHECK(!reactivated.retired_at.has_value());
}

GN_TEST("rejects a retiredAt value that is not a usable timestamp") {
	Fixture f;
	auto created = f.repository.create(input());
	created.retired_at = 0;
	GN_CHECK_THROWS_WITH(f.repository.save(created), std::invalid_argument, "retiredAt must be a positive epoch-millisecond integer");
	//TS の 1.5 (整数でない) は C++ では型で起きない。負の値で同じ検査を通す
	created.retired_at = -1;
	GN_CHECK_THROWS_WITH(f.repository.save(created), std::invalid_argument, "retiredAt must be a positive epoch-millisecond integer");
}

GN_TEST("rejects self-supersede and invalid card text") {
	Fixture f;
	const auto created = f.repository.create(input());
	GN_CHECK_THROWS_WITH(f.repository.update(created.id, supersede_with(created.id)), std::invalid_argument, "cannot supersede itself");
	auto blank = input();
	blank.situation = " ";
	GN_CHECK_THROWS(f.repository.create(blank));
}

GN_TEST("rejects a supersededBy chain that would form a cycle") {
	Fixture f;
	const auto first = f.repository.create(input());
	auto second_input = input();
	second_input.source_ref = "memory:second.md#decision";
	const auto second = f.repository.create(second_input);
	f.repository.update(first.id, supersede_with(second.id));
	GN_CHECK_THROWS_WITH(f.repository.update(second.id, supersede_with(first.id)), std::invalid_argument, "create a cycle");
	GN_CHECK(!f.repository.require_by_id(second.id).superseded_by.has_value());
}

//--- ここから C++ 版で足したケース ---

GN_TEST("stores tags with the exact JSON.stringify spelling and reads them back") {
	Fixture f;
	auto in = input();
	in.tags = { "設計", "quote\"back\\slash", "ctl\b\f\x7f", "😀" };
	const auto created = f.repository.create(in);
	GN_CHECK_EQ(f.raw_tags(created.id), std::string("[\"設計\",\"quote\\\"back\\\\slash\",\"ctl\\b\\f\x7f\",\"😀\"]"));
	GN_CHECK(f.repository.require_by_id(created.id).tags == in.tags);
}

GN_TEST("trims with JavaScript whitespace and limits text by UTF-16 length") {
	Fixture f;
	auto in = input();
	in.situation = "　  全角スペースで囲む 　";
	in.tags = { "﻿tag " };
	const auto created = f.repository.create(in);
	GN_CHECK_EQ(created.situation, std::string("全角スペースで囲む"));
	GN_CHECK(created.tags == std::vector<std::string>{ "tag" });

	//「あ」は UTF-16 で 1 単位 (UTF-8 では 3 バイト): 16384 文字は通り、16385 文字は落ちる
	std::string at_limit;
	for (int i = 0; i < 16'384; ++i) at_limit += "あ";
	in.situation = at_limit;
	in.source_ref = "memory:limit.md";
	GN_CHECK_EQ(f.repository.create(in).situation.size(), std::size_t{ 16'384 * 3 });
	in.source_ref = "memory:over.md";
	in.situation = at_limit + "あ";
	GN_CHECK_THROWS_WITH(f.repository.create(in), gn::domain::ValidationError, "situation must be at most 16384 characters");
	//BMP 外の文字は 2 単位
	std::string emoji;
	for (int i = 0; i < 8'193; ++i) emoji += "😀";
	in.situation = emoji;
	GN_CHECK_THROWS_WITH(f.repository.create(in), gn::domain::ValidationError, "at most 16384");
}

GN_TEST("stamps discard at creation, keeps it across saves, and hides discarded cards") {
	Fixture f;
	auto in = input();
	in.discard_reason = "ended-session";
	const auto discarded = f.repository.create(in);
	GN_CHECK(discarded.discarded_at == std::optional<std::int64_t>(discarded.created_at));
	GN_CHECK_EQ(f.repository.count(), std::int64_t{ 0 });
	GN_CHECK_EQ(f.repository.count({ .include_discarded = true }), std::int64_t{ 1 });

	CardPatch patch;
	patch.judgment = "Changed after discard";
	f.repository.update(discarded.id, patch);
	GN_CHECK(f.repository.require_by_id(discarded.id).discard_reason == std::optional<std::string>("ended-session"));

	auto bad = input();
	bad.discard_reason = "user-dismissed";
	GN_CHECK_THROWS_WITH(f.repository.create(bad), gn::domain::ValidationError, "discardReason");
}

GN_TEST("archives by feedback once and clears the archive with a later reset time") {
	Fixture f;
	const auto created = f.repository.create(input());
	const std::string before = f.repository.write_version();
	GN_CHECK(f.repository.archive_by_feedback(created.id));
	GN_CHECK(f.repository.write_version() != before);
	GN_CHECK(f.repository.is_archived_by_feedback(created.id));
	const std::string after_archive = f.repository.write_version();
	GN_CHECK(!f.repository.archive_by_feedback(created.id));
	GN_CHECK_EQ(f.repository.write_version(), after_archive);	//no-op では版を進めない

	f.repository.clear_feedback_archive(created.id);
	GN_CHECK(!f.repository.is_archived_by_feedback(created.id));
	GN_CHECK(f.repository.feedback_reset_at(created.id).has_value());
}

GN_TEST("sorts and pages with an id tiebreak and rejects unknown sort fields") {
	Fixture f;
	int n = 0;
	for (double confidence : { 0.5, 0.9, 0.5 }) {
		auto in = input();
		in.confidence = confidence;
		in.source_ref = "memory:sort-" + std::to_string(++n);
		f.repository.create(in);
	}
	CardListFilters by_confidence;
	by_confidence.sort = "confidence";
	by_confidence.order = "asc";
	GN_CHECK((ids_of(f.repository.list(by_confidence)) == std::vector<std::string>{ "card-1", "card-3", "card-2" }));
	by_confidence.limit = 1;
	by_confidence.offset = 1;
	GN_CHECK((ids_of(f.repository.list(by_confidence)) == std::vector<std::string>{ "card-3" }));
	GN_CHECK((ids_of(f.repository.list_page_after_id(std::string("card-1"), 10)) == std::vector<std::string>{ "card-2", "card-3" }));

	CardListFilters bad;
	bad.sort = "situation; DROP TABLE clone_cards";
	GN_CHECK_THROWS_WITH(f.repository.list(bad), std::invalid_argument, "Unsupported card sort field");
	CardListFilters zero;
	zero.limit = 0;
	GN_CHECK_THROWS_WITH(f.repository.list(zero), std::invalid_argument, "limit must be an integer >= 1");
}

GN_TEST("keeps the query text out of the SQL by binding it") {
	Fixture f;
	f.repository.create(input());
	CardListFilters query;
	query.query = "' OR 1=1 --";
	GN_CHECK(f.repository.list(query).empty());
}


//--- SQLite 版と PostgreSQL 版で結果が揃うことを見るケース (C++ 版で足した) ---

GN_TEST("matches query text like SQLite LIKE: ASCII case folded, wildcards kept, no escape character") {
	Fixture f;
	f.repository.create(input());
	auto other = input();
	other.situation = "ÉCOLE back\\slash 100% done";
	other.source_ref = "memory:other.md";
	f.repository.create(other);
	const auto search = [&](const std::string& query) {
		CardListFilters filters;
		filters.order = "asc";
		filters.query.emplace(query);
		return ids_of(f.repository.list(filters));
	};
	GN_CHECK((search("VIABLE") == std::vector<std::string>{ "card-1" }));
	GN_CHECK((search("Écol") == std::vector<std::string>{ "card-2" }));	//ASCII の c・o・l だけ畳む
	GN_CHECK(search("école").empty());									//É と é は畳まない
	GN_CHECK((search("back\\slash") == std::vector<std::string>{ "card-2" }));
	GN_CHECK((search("100%done") == std::vector<std::string>{ "card-2" }));	//% は wildcard のまま
	GN_CHECK((search("multiple_viable") == std::vector<std::string>{ "card-1" }));	//_ は 1 文字
}

GN_TEST("pages by id in byte order and lists the cards a card superseded") {
	Fixture f;
	for (int i = 1; i <= 10; ++i) {
		auto in = input();
		in.source_ref = "memory:page-" + std::to_string(i);
		f.repository.create(in);
	}
	GN_CHECK((ids_of(f.repository.list_page_after_id(std::nullopt, 3)) == std::vector<std::string>{ "card-1", "card-10", "card-2" }));
	GN_CHECK((ids_of(f.repository.list_page_after_id(std::string("card-10"), 2)) == std::vector<std::string>{ "card-2", "card-3" }));
	f.repository.update("card-3", supersede_with("card-1"));
	f.repository.update("card-2", supersede_with("card-1"));
	GN_CHECK((ids_of(f.repository.list_superseded_by_card_id("card-1")) == std::vector<std::string>{ "card-2", "card-3" }));
}

GN_TEST("filters by category and tag with exact matches only") {
	Fixture f;
	auto in = input();
	in.category = "review";
	in.tags = { "Design" };
	f.repository.create(in);
	CardListFilters by_category;
	by_category.category = " review ";
	GN_CHECK_EQ(f.repository.list(by_category).size(), std::size_t{ 1 });
	CardListFilters by_tag;
	by_tag.tag = "design";
	GN_CHECK(f.repository.list(by_tag).empty());
	by_tag.tag = "Design";
	GN_CHECK_EQ(f.repository.list(by_tag).size(), std::size_t{ 1 });
}
