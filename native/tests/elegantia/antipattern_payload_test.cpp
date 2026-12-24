// Domain: elegantia-route
//test/elegantia/antipattern-payload.test.ts の移植
#include <string>

#include "check.hpp"
#include "elegantia/antipattern_payload.hpp"
#include "elegantia/quality_route_eligibility.hpp"
#include "json/stringify.hpp"

namespace {

gn::domain::CloneCard card() {
	gn::domain::CloneCard c;
	c.id = "01CARD";
	c.domain = "work";
	c.visibility = "public";
	c.situation = "An API handler calls another service synchronously on every request";
	c.judgment = "Cache or pre-resolve upstream data; never block a request on it\nsecond line";
	c.rationale = "Responses over one second are defects";
	c.tags = { "latency" };
	c.confidence = 0.9;
	c.source_ref = "memory:private/notes.md#card-sha256-abc";
	c.source_tier = 1;
	c.created_at = 1;
	c.updated_at = 1;
	return c;
}

std::size_t code_points(const std::string& s) {
	std::size_t n = 0;
	for (const char c : s) n += (static_cast<unsigned char>(c) & 0xC0) != 0x80 ? 1 : 0;
	return n;
}

}

GN_TEST("anchors on the card id and never carries the ingest sourceRef") {
	const auto payload = gn::elegantia::to_elegantia_antipattern(card());
	const std::string json = gn::json::stringify(gn::elegantia::antipattern_payload_json(payload));
	GN_CHECK_EQ(json, std::string(R"({"sourceRef":"genius:card:01CARD","title":"Cache or pre-resolve upstream data; never block a request on it",)"
		R"("summary":"Responses over one second are defects","detect":["An API handler calls another service synchronously on every request"],)"
		R"("fix":"Cache or pre-resolve upstream data; never block a request on it\nsecond line","tags":["latency"],"augur":null})"));
	GN_CHECK(json.find("private/notes.md") == std::string::npos);
}

GN_TEST("truncates long titles") {
	auto c = card();
	c.judgment = std::string(300, 'x');
	const auto payload = gn::elegantia::to_elegantia_antipattern(c);
	GN_CHECK_EQ(code_points(payload.title), std::size_t{ 120 });
	GN_CHECK(payload.title.ends_with("…"));
}

GN_TEST("accepts only public, active cards") {
	using gn::elegantia::quality_route_eligible;
	GN_CHECK(quality_route_eligible(card()));
	auto sensitive = card();
	sensitive.visibility = "sensitive";
	GN_CHECK(!quality_route_eligible(sensitive));
	auto superseded = card();
	superseded.superseded_by = "01NEXT";
	GN_CHECK(!quality_route_eligible(superseded));
	auto retired = card();
	retired.retired_at = 5;
	GN_CHECK(!quality_route_eligible(retired));
}

//--- C++ 版で足したもの ---

GN_TEST("counts the title in code points and drops a discarded card") {
	auto c = card();
	c.judgment = std::string(119, 'x') + "😀";
	GN_CHECK_EQ(gn::elegantia::to_elegantia_antipattern(c).title, c.judgment);
	c.judgment += "y";
	GN_CHECK_EQ(gn::elegantia::to_elegantia_antipattern(c).title, std::string(119, 'x') + "…");
	auto discarded = card();
	discarded.discarded_at = 9;
	GN_CHECK(!gn::elegantia::quality_route_eligible(discarded));
}

GN_TEST_MAIN()
