// Domain: judgment-outcome
//Memoria の行動ログの読み手と絞り込み・判定の出力の検証 (spec/feature/outcome-lifelog.md §3〜§5、W4c)。Node 版には無い
#include <algorithm>
#include <cmath>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "check.hpp"
#include "config/errors.hpp"
#include "distill/schema_issue.hpp"
#include "domain/outcome_proposal.hpp"
#include "outcome/fake_lifelog.hpp"
#include "outcome/lifelog/evidence_filter.hpp"
#include "outcome/lifelog/memoria_lifelog_reader.hpp"
#include "outcome/lifelog/proposal_completion.hpp"
#include "outcome/proposal_message.hpp"
#include "text/js_date.hpp"
#include "text/js_number.hpp"

using namespace gn::outcome;
using gn::test::FakeLifelogServices;

namespace {

constexpr std::int64_t DAY = 24LL * 60 * 60 * 1'000;
constexpr std::int64_t DECIDED = 1'796'126'400'000LL;	//2026-12-01T12:00:00Z

std::string day(int offset) { return gn::text::iso_date_of_day(gn::text::local_day_number(static_cast<double>(DECIDED)) + offset); }

MemoriaLifelogReader reader_of(FakeLifelogServices& services) { return MemoriaLifelogReader({ .base_url = gn::test::FAKE_MEMORIA, .fetch = services.fetch() }); }

const LifelogEvent* find_kind(const LifelogCollection& collection, const std::string& kind) {
	const auto found = std::ranges::find(collection.events, kind, &LifelogEvent::kind);
	return found == collection.events.end() ? nullptr : &*found;
}

bool skipped(const LifelogCollection& collection, const std::string& kind) {
	return std::ranges::find(collection.skipped_kinds, kind) != collection.skipped_kinds.end();
}

}

GN_TEST("reads every kind of the activity log for the period with GET only, day by day") {
	FakeLifelogServices services;
	services.memoria["/api/activity/events?date=" + day(1)] =
		R"({"items":[{"id":11,"kind":"git_commit","content":"feat:  ship behind\n a feature flag"},{"id":12,"kind":"task_done","content":"flag を外す"}],"total":2})";
	services.memoria["/api/activity/work-time?date=" + day(0)] = R"({"work_total_sec":3600,"by_kind":[{"kind":"work","total_sec":3600},{"kind":"game","total_sec":0}]})";
	services.memoria["/api/activity/apps?date=" + day(0)] = R"({"items":[{"process_name":"small.exe","total_sec":60},{"process_name":"editor.exe","total_sec":600}]})";
	services.memoria["/api/activity/games?date=" + day(2)] = R"({"items":[{"source":"app","title":"Some Game","duration_min":45}]})";
	services.memoria["/api/worklog/browsing?date=" + day(1)] =
		R"({"visits":[{"url":"https://docs.example/secret-path?q=1","title":"private title","domain":"docs.example","catalog":{"site_name":"Docs","kind":"reference"}}],"top_domains":[{"domain":"docs.example","pages":3}]})";
	services.memoria["/api/worklog/server-events?date=" + day(1)] = R"({"items":[{"id":5,"type":"downtime"}]})";
	services.memoria["/api/locations/days"] = R"({"days":[{"day":")" + day(1) + R"(","points":2},{"day":"2020-01-01","points":9}]})";
	services.memoria["/api/locations?date=" + day(1)] =
		R"({"points":[{"id":1,"lat":35.681,"lon":139.767,"place_name":"駅前の喫茶店"},{"id":2,"lat":35.682,"lon":139.768,"place_name":"駅前の喫茶店"},{"id":3,"lat":35.7,"lon":139.7,"place_name":null}]})";
	services.memoria["/api/meals"] = R"({"meals":[{"id":7,"eaten_at":")" + day(1) + R"(T12:30","description":"そば"},{"id":8,"eaten_at":")" + day(20) + R"(T12:30","description":"外"}],"total":2})";
	services.memoria["/api/tasks"] = R"({"items":[{"id":21,"title":"flag の後片付け","status":"done","updated_at":")" + day(2) + R"(T12:00:00"},{"id":22,"title":"古い","status":"done","updated_at":"2020-01-01 00:00:00"}]})";
	services.memoria["/api/trends/work-hours"] = R"({"items":[{"date":")" + day(-1) + R"(","minutes":100},{"date":")" + day(1) + R"(","minutes":200},{"date":")" + day(2) + R"(","minutes":null}]})";

	const LifelogCollection collection = reader_of(services).collect({ .from = DECIDED, .to = DECIDED + 2 * DAY }, DECIDED + 5 * DAY);

	const LifelogEvent* commit = find_kind(collection, "git_commit");
	GN_CHECK(commit != nullptr);
	GN_CHECK_EQ(commit->date, day(1));
	GN_CHECK(commit->memoria_id == std::optional<std::string>("11"));
	GN_CHECK_EQ(commit->text, std::string("コミット: feat: ship behind a feature flag"));
	GN_CHECK_EQ(find_kind(collection, "task_done")->text, std::string("タスクを終えた: flag を外す"));
	GN_CHECK_EQ(find_kind(collection, "work_time")->text, std::string("作業時間 60 分 (work 60 分)"));
	GN_CHECK_EQ(find_kind(collection, "app")->text, std::string("使ったアプリ: editor.exe 10 分、small.exe 1 分"));
	GN_CHECK_EQ(find_kind(collection, "game")->text, std::string("遊んだゲーム: Some Game 45 分"));
	GN_CHECK_EQ(find_kind(collection, "browsing")->text, std::string("見たサイト: docs.example (Docs、reference) 3 ページ"));
	GN_CHECK_EQ(find_kind(collection, "server_event")->text, std::string("サーバの出来事: downtime"));
	GN_CHECK_EQ(find_kind(collection, "location")->text, std::string("行った場所: 駅前の喫茶店"));
	GN_CHECK_EQ(std::ranges::count(collection.events, "location", &LifelogEvent::kind), std::ptrdiff_t{ 1 });
	GN_CHECK_EQ(find_kind(collection, "meal")->text, std::string("食事: そば"));
	GN_CHECK_EQ(std::ranges::count(collection.events, "meal", &LifelogEvent::kind), std::ptrdiff_t{ 1 });
	GN_CHECK_EQ(find_kind(collection, "task")->text, std::string("タスク (完了): flag の後片付け"));
	GN_CHECK_EQ(std::ranges::count(collection.events, "task", &LifelogEvent::kind), std::ptrdiff_t{ 1 });
	GN_CHECK_EQ(find_kind(collection, "trend_work_hours")->text,
		std::string("1 日の作業時間: 判断の前 100 分 (1 日の平均)、判断の後 200 分 (1 日の平均)"));
	GN_CHECK(std::ranges::is_sorted(collection.events, {}, &LifelogEvent::date));
	//データの無かった種類は黙って減らさず、飛ばしたと書く
	GN_CHECK(skipped(collection, "codex_prompt") && skipped(collection, "discord_message") && skipped(collection, "trend_gps_walking"));
	GN_CHECK(!skipped(collection, "git_commit") && !skipped(collection, "meal"));

	GN_CHECK_EQ(services.count("/api/activity/work-time?date="), std::size_t{ 3 });
	GN_CHECK_EQ(services.count("/api/locations?date="), std::size_t{ 1 });
	GN_CHECK_EQ(services.count("/api/visits"), std::size_t{ 0 });
	GN_CHECK_EQ(services.count("/api/trends/github"), std::size_t{ 0 });
	for (const auto& call : services.calls) {
		GN_CHECK_EQ(call.method, std::string("GET"));
		GN_CHECK(!call.return_redirects && call.body.empty());
	}
}

GN_TEST("drops Discord bodies, page titles, URLs and raw coordinates before anything leaves the reader") {
	FakeLifelogServices services;
	services.memoria["/api/activity/events?date=" + day(0)] =
		R"({"items":[{"id":1,"kind":"discord_message","content":"内緒の話"},{"id":2,"kind":"discord_message","content":"もう 1 つ"},{"id":3,"kind":"discord_voice","content":"通話の題"}]})";
	services.memoria["/api/worklog/browsing?date=" + day(0)] =
		R"({"visits":[{"url":"https://a.example/private","title":"見た記事の題","domain":"a.example","catalog":null}],"top_domains":[{"domain":"a.example","pages":1}]})";
	services.memoria["/api/locations/days"] = R"({"days":[{"day":")" + day(0) + R"("}]})";
	services.memoria["/api/locations?date=" + day(0)] = R"({"points":[{"id":1,"lat":35.681,"lon":139.767,"place_name":"図書館","place_address":"どこかの住所"}]})";
	const LifelogCollection collection = reader_of(services).collect({ .from = DECIDED, .to = DECIDED }, DECIDED);

	std::string all;
	for (const LifelogEvent& event : collection.events) all += event.text + "\n";
	for (const std::string hidden : { "内緒", "もう 1 つ", "通話の題", "private", "見た記事", "35.681", "139.767", "住所" }) GN_CHECK(all.find(hidden) == std::string::npos);
	GN_CHECK_EQ(find_kind(collection, "discord_message")->text, std::string("Discord の発言 2 件"));
	GN_CHECK(!find_kind(collection, "discord_message")->memoria_id.has_value());
}

GN_TEST("skips a kind whose API this Memoria does not have, but fails the whole collection on an API error") {
	FakeLifelogServices missing;
	missing.memoria_status["/api/activity/games"] = 404;
	missing.memoria_status["/api/locations/days"] = 404;
	missing.memoria["/api/activity/events?date=" + day(0)] = R"({"items":[{"id":1,"kind":"git_commit","content":"x"}]})";
	const LifelogCollection collection = reader_of(missing).collect({ .from = DECIDED, .to = DECIDED + 3 * DAY }, DECIDED + 3 * DAY);
	GN_CHECK(skipped(collection, "game") && skipped(collection, "location"));
	GN_CHECK_EQ(missing.count("/api/activity/games"), std::size_t{ 1 });

	FakeLifelogServices broken;
	broken.memoria_status["/api/activity/apps"] = 500;
	try {
		(void)reader_of(broken).collect({ .from = DECIDED, .to = DECIDED }, DECIDED);
		GN_CHECK(false);
	} catch (const LifelogReadError& error) {
		GN_CHECK_EQ(std::string(error.what()), std::string("Memoria GET /api/activity/apps returned HTTP 500"));
	}
	FakeLifelogServices shapeless;
	shapeless.memoria["/api/activity/apps?date=" + day(0)] = R"({"rows":[]})";
	GN_CHECK_THROWS_WITH(reader_of(shapeless).collect({ .from = DECIDED, .to = DECIDED }, DECIDED), LifelogReadError, "items array");
}

GN_TEST("follows the pages of a busy day and accepts only loopback Memoria") {
	std::vector<std::string> offsets;
	const gn::net::Fetch fetch = [&](const std::string& url, const portus::FetchRequest&) {
		portus::FetchResponse response;
		response.status = url.find("/api/activity/events") == std::string::npos ? 404 : 200;
		if (response.status == 404) return response;
		const std::size_t at = url.find("offset=");
		offsets.push_back(url.substr(at + 7));
		//Memoria の上限が要求より小さくても、total まで読む
		response.body = offsets.back() == "0" ? R"({"items":[{"id":1,"kind":"git_commit","content":"a"},{"id":2,"kind":"git_commit","content":"b"}],"total":3})"
											  : R"({"items":[{"id":3,"kind":"git_commit","content":"c"}],"total":3})";
		return response;
	};
	const MemoriaLifelogReader reader({ .base_url = "http://localhost:5180", .fetch = fetch });
	const LifelogCollection collection = reader.collect({ .from = DECIDED, .to = DECIDED }, DECIDED);
	GN_CHECK_EQ(collection.events.size(), std::size_t{ 3 });
	const std::vector<std::string> expected{ "0", "2" };
	GN_CHECK(offsets == expected);
	GN_CHECK_THROWS_WITH(MemoriaLifelogReader({ .base_url = "https://memoria.invalid", .fetch = fetch }), gn::config::ConfigError, "loopback host");
}

namespace {

struct ScriptedEmbedder final : gn::embedding::EmbeddingClient {
	std::string model_name = "fake";
	std::vector<std::size_t> batches;
	const std::string& model() const override { return model_name; }
	int dimension() const override { return 2; }
	void assert_ready() override {}
	//"sim=<x>" で終わる文は、カード (1, 0) との類似度が x になるベクトル
	std::vector<gn::embedding::Vector> embed(std::span<const std::string> texts) override {
		batches.push_back(texts.size());
		std::vector<gn::embedding::Vector> vectors;
		for (const std::string& text : texts) {
			const std::size_t at = text.find("sim=");
			const double x = at == std::string::npos ? 1.0 : gn::text::js_string_to_number(std::string_view(text).substr(at + 4));
			gn::embedding::Vector vector;
			vector.push_back(x);
			vector.push_back(std::sqrt(1 - x * x));
			vectors.push_back(std::move(vector));
		}
		return vectors;
	}
};

std::vector<LifelogEvent> scored_events(const std::vector<std::string>& texts) {
	std::vector<LifelogEvent> events;
	for (const std::string& text : texts) events.push_back({ .kind = "git_commit", .date = "2026-12-0" + std::to_string(events.size() + 1), .memoria_id = std::nullopt, .text = text });
	return events;
}

}

GN_TEST("keeps the closest events in date order, embeds repeated texts once, and keeps nothing below the threshold") {
	ScriptedEmbedder embedder;
	const std::vector<std::string> texts{ "sim=0.2", "sim=0.9", "sim=0.5", "sim=0.9" };
	const auto kept = filter_evidence(embedder, "card", scored_events(texts), { .max_evidence = 3, .min_similarity = 0.35 });
	std::vector<std::string> dates;
	for (const LifelogEvent& event : kept) dates.push_back(event.date);
	const std::vector<std::string> expected{ "2026-12-02", "2026-12-03", "2026-12-04" };
	GN_CHECK(dates == expected);
	GN_CHECK_EQ(embedder.batches.at(0), std::size_t{ 4 });

	const std::vector<std::string> far{ "sim=0.2", "sim=0.34" };
	GN_CHECK(filter_evidence(embedder, "card", scored_events(far), { .max_evidence = 3, .min_similarity = 0.35 }).empty());
	const std::size_t calls = embedder.batches.size();
	GN_CHECK(filter_evidence(embedder, "card", {}, { .max_evidence = 3, .min_similarity = 0.35 }).empty());
	GN_CHECK_EQ(embedder.batches.size(), calls);

	std::vector<std::string> many;
	for (int i = 0; i < 150; ++i) many.push_back("event " + std::to_string(i) + " sim=0.6");
	embedder.batches.clear();
	GN_CHECK_EQ(filter_evidence(embedder, "card", scored_events(many), { .max_evidence = 30, .min_similarity = 0.35 }).size(), std::size_t{ 30 });
	const std::vector<std::size_t> batches{ 64, 64, 23 };
	GN_CHECK(embedder.batches == batches);
}

GN_TEST("turns the model output into a judgment, and an unsupported verdict into unknown") {
	const auto parse = [](const std::string& text) { return parse_proposal_judgment(gn::json::parse(text), 3, "card judgment"); };
	const auto judgment = parse(R"({"verdict":"mismatch","adoptedDecision":"延期した","actualResult":" 1 週間遅れた ","evidence":[3,1,3],"confidence":0.8})");
	GN_CHECK(judgment.has_value());
	GN_CHECK_EQ(judgment->verdict, std::string("mismatch"));
	GN_CHECK_EQ(judgment->actual_result, std::string("1 週間遅れた"));
	const std::vector<std::size_t> evidence{ 0, 2 };
	GN_CHECK(judgment->evidence == evidence);
	//読み取れない採用した判断はカードの judgment
	GN_CHECK_EQ(parse(R"({"verdict":"match","adoptedDecision":null,"actualResult":"r","evidence":[1],"confidence":1})")->adopted_decision, std::string("card judgment"));
	GN_CHECK(!parse(R"({"verdict":"unknown","adoptedDecision":"","actualResult":"","evidence":[],"confidence":0})").has_value());
	GN_CHECK(!parse(R"({"verdict":"match","adoptedDecision":"a","actualResult":"r","evidence":[],"confidence":0.9})").has_value());
	for (const std::string bad : {
			 R"({"verdict":"probably","actualResult":"r","evidence":[1],"confidence":0.9})",
			 R"({"verdict":"match","actualResult":"r","evidence":[4],"confidence":0.9})",
			 R"({"verdict":"match","actualResult":"r","evidence":[0],"confidence":0.9})",
			 R"({"verdict":"match","actualResult":"r","evidence":[1.5],"confidence":0.9})",
			 R"({"verdict":"match","actualResult":"","evidence":[1],"confidence":0.9})",
			 R"({"verdict":"match","actualResult":"r","evidence":[1],"confidence":1.2})",
			 R"({"verdict":"match","actualResult":"r","evidence":[1],"confidence":0.9,"extra":1})",
			 R"([])",
		 }) {
		GN_CHECK_THROWS_WITH(parse(bad), gn::distill::SchemaError, "schema validation failed");
	}
}

GN_TEST("shows only the verdict, confidence and per-kind counts in the follow-up, and reads 確定 / 却下 exactly") {
	gn::domain::OutcomeProposal proposal;
	proposal.card_id = "card-1";
	proposal.verdict = "match";
	proposal.adopted_decision = "内部の判断の文";
	proposal.actual_result = "内部の結果の文";
	proposal.confidence = 0.8;
	proposal.status = "proposed";
	proposal.evidence.push_back({ .kind = "task_done", .date = "2026-12-04", .memoria_id = "9" });
	proposal.evidence.push_back({ .kind = "git_commit", .date = "2026-12-05", .memoria_id = "8" });
	proposal.evidence.push_back({ .kind = "git_commit", .date = "2026-12-02", .memoria_id = "7" });
	proposal.evidence.push_back({ .kind = "brand_new_kind", .date = "2026-12-06", .memoria_id = std::nullopt });
	GN_CHECK_EQ(format_outcome_proposal_text(proposal),
		std::string("案: 一致 (確からしさ 0.8)\n"
					"根拠: コミット 2 件 (12/02〜12/05)、タスク完了 1 件 (12/04)、そのほか 1 件 (12/06)\n"
					"案のとおりなら「確定」、案を捨てるなら「却下」とだけ返信してください。"));
	GN_CHECK(parse_outcome_proposal_reply(" 確定\n") == std::optional<std::string>("confirm"));
	GN_CHECK(parse_outcome_proposal_reply("却下") == std::optional<std::string>("reject"));
	GN_CHECK(!parse_outcome_proposal_reply("確定申告が終わった").has_value());
	GN_CHECK(!parse_outcome_proposal_reply("一致\n出せた").has_value());
}

GN_TEST_MAIN()
