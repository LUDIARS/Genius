// Domain: service-runtime
//本物の service と PostgreSQL の上の HTTP API (test/api/clone-api.test.ts の移植)。埋め込み・公開の確認・判定・ingest だけが偽物
//  要求の本文の誤り・応答の綴りの細かい所は gn.api.node_compat が Node 版と比べるので、ここは service までつないだ動きを見る
#include <algorithm>
#include <atomic>
#include <functional>
#include <future>
#include <latch>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <vector>

#include "api/app.hpp"
#include "cards/pg_card_repository.hpp"
#include "check.hpp"
#include "json/parse.hpp"
#include "json/stringify.hpp"
#include "pg/values.hpp"
#include "pg_migrated_session.hpp"
#include "runtime/api_backend.hpp"

using namespace gn;
using json::Value;

namespace {

constexpr std::size_t DIMENSION = 1024;

//同時に呼ばれるので、数は atomic
class SyntheticEmbedder final : public embedding::EmbeddingClient {
public:
	const std::string& model() const override { return model_; }
	int dimension() const override { return static_cast<int>(DIMENSION); }
	void assert_ready() override {
		++ready_checks;
		if (!available) throw std::runtime_error("backend unavailable");
	}
	std::vector<embedding::Vector> embed(std::span<const std::string> texts) override {
		calls += static_cast<int>(texts.size());
		++invocations;
		std::vector<embedding::Vector> out;
		for (const std::string& text : texts) {
			embedding::Vector vector(DIMENSION, 0.0);
			vector[text.contains("alpha") ? 0 : text.contains("beta") ? 1 : 2] = 1;
			out.push_back(std::move(vector));
		}
		return out;
	}
	std::atomic<int> calls = 0;
	std::atomic<int> invocations = 0;
	std::atomic<int> ready_checks = 0;
	bool available = true;

private:
	std::string model_ = "synthetic-local";
};

//"private-marker" を含む public のカードを sensitive に落とす
class KeywordGate final : public distill::PublicCardGate {
public:
	domain::DistilledCard check(const domain::DistilledCard& card) override {
		if (card.visibility == "sensitive") return card;
		++checked;
		if (during_check) during_check();
		domain::DistilledCard out = card;
		if ((card.situation + card.judgment + card.rationale).contains("private-marker")) out.visibility = "sensitive";
		return out;
	}
	std::atomic<int> checked = 0;
	std::function<void()> during_check;
};

class SeatClassifier final : public classify::Classifier {
public:
	classify::NoulJudgment noul(const classify::NoulRequest&) override { throw std::logic_error("noul is not used by seat proposals"); }
	classify::ChoiceJudgment choice(const classify::ChoiceRequest&) override { return { .label = "architecture", .confidence = 0.8 }; }
};

class NoLlm final : public distill::DistillLlm {
public:
	void assert_ready() override {}
	std::string complete(const distill::DistillCompletionRequest&) override { throw std::logic_error("the LLM is not used here"); }
};

struct Reply {
	int status = 0;
	Value body;

	const Value& operator[](const char* key) const {
		const Value* value = body.find(key);
		if (value == nullptr) throw test::Failure(std::string("missing key ") + key + " in " + json::stringify(body));
		return *value;
	}
	std::string text(const char* key) const { return (*this)[key].as_string(); }
	double number(const char* key) const { return (*this)[key].as_number(); }
};

double number_at(const Value& object, const char* key) { return object.find(key)->as_number(); }

std::vector<std::string> ids_in(const Value& cards) {
	std::vector<std::string> ids;
	for (const Value& card : cards.as_array()) ids.push_back(card.find("id")->as_string());
	return ids;
}
std::vector<std::string> sorted(std::vector<std::string> values) {
	std::ranges::sort(values);
	return values;
}
std::vector<std::string> list_of(std::initializer_list<const char*> values) {
	std::vector<std::string> out;
	for (const char* value : values) out.emplace_back(value);
	return out;
}
std::vector<std::string> id_list(std::initializer_list<const domain::CloneCard*> cards) {
	std::vector<std::string> out;
	for (const domain::CloneCard* card : cards) out.push_back(card->id);
	return out;
}

struct Harness : test::PgMigratedSession {
	SyntheticEmbedder embedder;
	KeywordGate gate;
	SeatClassifier classifier;
	NoLlm llm;
	std::vector<std::string> warnings;
	std::optional<ingest::IngestOptions> ingest_options;
	runtime::ApiBackend backend{ { .pool = *pool, .embedder = embedder, .public_card_gate = gate, .llm = llm, .classifier = &classifier,
		.warning_sink = [this](const std::string& message) { warnings.push_back(message); } } };
	services::CardService& cards = backend.cards();
	api::ApiApp app{ backend.services(ingest_api()), { .warning_sink = [this](const std::string& message) { warnings.push_back(message); } } };

	api::IngestApi ingest_api() {
		const auto run = [] {
			ingest::IngestRunRecord record;
			record.id = "01RUN";
			record.sources.emplace_back("memory");
			record.status = "running";
			record.started_at = 1;
			return record;
		};
		return {
			.start = [this, run](const ingest::IngestOptions& options) {
				ingest_options = options;
				return run();
			},
			.status = [run](const std::string& id) { return id == "01RUN" ? std::optional(run()) : std::nullopt; },
			.unresolved_failures = [](const std::vector<std::string>&) -> std::int64_t { return 0; },
		};
	}

	Reply request(const std::string& method, const std::string& url, const std::optional<std::string>& body = {}) {
		const std::size_t question = url.find('?');
		api::ApiRequest request;
		request.method = method;
		request.path = url.substr(0, question);
		if (question != std::string::npos) request.query = api::parse_query(std::string_view(url).substr(question + 1));
		if (body) {
			request.content_type = "application/json";
			request.body = *body;
		}
		const api::ApiResponse response = app.handle(std::move(request));
		return { response.status, json::parse(response.body) };
	}
	Reply get(const std::string& url) { return request("GET", url); }
	Reply post(const std::string& url, const std::string& body) { return request("POST", url, body); }
	Reply patch(const std::string& id, const std::string& body) { return request("PATCH", "/api/clone/cards/" + id, body); }

	domain::CloneCard create(const std::string& domain, const std::string& visibility, const std::string& text, const std::string& source_ref,
		int tier = 1, std::optional<std::string> category = {}) {
		domain::CreateCardInput input;
		input.domain = domain;
		input.visibility = visibility;
		input.category = std::move(category);
		input.situation = text + " situation";
		input.judgment = text + " judgment";
		input.rationale = text + " rationale";
		input.tags.push_back(text);
		input.confidence = 0.9;
		input.source_ref = source_ref;
		input.source_tier = tier;
		return cards.save_with_embedding(input);
	}
	std::vector<std::string> listed(const std::string& query = "") {
		const Reply reply = get("/api/clone/cards" + query);
		GN_CHECK_EQ(reply.status, 200);
		return ids_in(reply["cards"]);
	}
};

std::string card_body(const std::string& domain, const std::string& visibility, const std::string& text) {
	return R"({"domain":")" + domain + R"(","visibility":")" + visibility + R"(","category":null,"situation":")" + text + R"( situation","judgment":")"
		+ text + R"( judgment","rationale":")" + text + R"( rationale","tags":[")" + text + R"("],"confidence":0.9})";
}

constexpr const char* OUTCOME_BODY =
	R"({"adoptedDecision":"Ship behind a flag","actualResult":"Rolled out without incidents","verdict":"match","recordedBy":"neco"})";
constexpr const char* MISMATCH_BODY =
	R"({"adoptedDecision":"Ship behind a flag","actualResult":"Rolled out without incidents","verdict":"mismatch","recordedBy":"neco","via":"ui"})";

}

GN_TEST("answers healthz from the front worker alone, without reading cards") {
	Harness h;
	const Reply reply = h.get("/healthz");
	GN_CHECK_EQ(reply.status, 200);
	GN_CHECK_EQ(json::stringify(reply.body), std::string(R"({"ok":true})"));
	GN_CHECK_EQ(h.embedder.ready_checks.load(), 0);
}

GN_TEST("/api/health は依存を見ずに、名前と版を答える") {
	Harness h;
	const Reply reply = h.get("/api/health");
	GN_CHECK_EQ(reply.status, 200);
	GN_CHECK_EQ(json::stringify(reply.body), std::string(R"({"ok":true,"service":"genius","version":"unknown"})"));
	GN_CHECK_EQ(h.embedder.ready_checks.load(), 0);
}

GN_TEST("reports model readiness and card count from readyz") {
	Harness h;
	h.create("work", "public", "alpha", "fixture:alpha");
	const Reply reply = h.get("/readyz");
	GN_CHECK_EQ(reply.status, 200);
	GN_CHECK_EQ(json::stringify(reply.body), std::string(R"({"ok":true,"model":"synthetic-local","cards":1,"ollama":true,"buildStale":false})"));
}

GN_TEST("returns 503 from readyz when the embedding backend is unavailable") {
	Harness h;
	h.embedder.available = false;
	const Reply reply = h.get("/readyz");
	GN_CHECK_EQ(reply.status, 503);
	GN_CHECK_EQ(json::stringify(reply.body), std::string(R"({"ok":false,"model":"synthetic-local","cards":0,"ollama":false,"buildStale":false})"));
}

GN_TEST("queries by quadrant, excludes superseded cards, and obeys k") {
	Harness h;
	const auto alpha = h.create("work", "public", "alpha", "fixture:alpha");
	h.create("work", "sensitive", "alpha private", "fixture:private");
	h.create("hobby", "public", "alpha hobby", "fixture:hobby");
	const auto old = h.create("work", "public", "alpha old", "fixture:old");
	h.cards.mark_superseded(old.id, alpha.id);
	const Reply reply = h.post("/api/clone/query", R"({"text":"alpha","domain":"work","visibility":"public","k":1})");
	GN_CHECK_EQ(reply.status, 200);
	GN_CHECK_EQ(ids_in(reply["cards"]), id_list({ &alpha }));
	GN_CHECK(reply.number("tookMs") >= 0);
}

GN_TEST("batches several queries into a single embedding round trip") {
	Harness h;
	const auto alpha = h.create("work", "public", "alpha", "fixture:alpha");
	const auto beta = h.create("hobby", "public", "beta", "fixture:beta");
	const int before = h.embedder.invocations.load();
	const Reply reply = h.post("/api/clone/query-batch", R"({"queries":[{"text":"alpha","domain":"work","k":1},{"text":"beta","domain":"hobby","k":1}]})");
	GN_CHECK_EQ(reply.status, 200);
	GN_CHECK_EQ(h.embedder.invocations.load(), before + 1);
	const auto& results = reply["results"].as_array();
	GN_CHECK_EQ(results.size(), std::size_t{ 2 });
	GN_CHECK_EQ(ids_in(*results[0].find("cards")), id_list({ &alpha }));
	GN_CHECK_EQ(ids_in(*results[1].find("cards")), id_list({ &beta }));
}

GN_TEST("supports card create, list, get, and patch without exposing DELETE") {
	Harness h;
	const Reply created = h.post("/api/clone/cards", card_body("work", "public", "alpha"));
	GN_CHECK_EQ(created.status, 201);
	const std::string id = created.text("id");
	const int calls = h.embedder.calls.load();
	const Reply patched = h.patch(id, R"({"domain":"hobby"})");
	GN_CHECK_EQ(patched.status, 200);
	GN_CHECK_EQ(patched.text("domain"), std::string("hobby"));
	GN_CHECK_EQ(h.embedder.calls.load(), calls + 1);
	const Reply fetched = h.get("/api/clone/cards/" + id);
	GN_CHECK_EQ(fetched.status, 200);
	GN_CHECK_EQ(fetched.text("domain"), std::string("hobby"));
	std::vector<std::string> only;
	only.push_back(id);
	GN_CHECK_EQ(h.listed("?domain=hobby&tag=alpha&q=alpha&limit=10&offset=0"), only);
	GN_CHECK_EQ(h.get("/api/clone/cards/does-not-exist").status, 404);
	GN_CHECK_EQ(h.request("DELETE", "/api/clone/cards/" + id).status, 404);
}

GN_TEST("starts an ingest run and exposes known and unknown run status") {
	Harness h;
	const Reply started = h.post("/api/clone/ingest/run", R"({"sources":["claude-jsonl"],"tier2":true,"budgetFiles":7,"allowMissing":true})");
	GN_CHECK_EQ(started.status, 202);
	GN_CHECK_EQ(json::stringify(started.body), std::string(R"({"id":"01RUN","status":"running"})"));
	GN_CHECK(h.ingest_options.has_value());
	GN_CHECK_EQ(*h.ingest_options->sources, list_of({ "claude-jsonl" }));
	GN_CHECK(h.ingest_options->tier2 == true && h.ingest_options->budget_files == 7 && h.ingest_options->allow_missing == true
		&& h.ingest_options->retry_failed == false);
	const Reply status = h.get("/api/clone/ingest/runs/01RUN");
	GN_CHECK_EQ(status.status, 200);
	GN_CHECK_EQ(json::stringify(status.body), std::string(R"({"id":"01RUN","sources":["memory"],"status":"running","filesProcessed":0,"cardsCreated":0,)"
		R"("cardsMerged":0,"skipped":0,"failedDocuments":0,"elegantia":null,"startedAt":1,"finishedAt":null,"error":null,"unresolvedFailures":0})"));
	GN_CHECK_EQ(h.get("/api/clone/ingest/runs/unknown").status, 404);
}

GN_TEST("accepts tier2 without budgetFiles and forwards it as an unbounded run") {
	Harness h;
	GN_CHECK_EQ(h.post("/api/clone/ingest/run", R"({"sources":["claude-jsonl","codex-jsonl"],"tier2":true})").status, 202);
	GN_CHECK(!h.ingest_options->budget_files.has_value());
	GN_CHECK(h.ingest_options->tier2 == true && h.ingest_options->allow_missing == false);
}

GN_TEST("reports stats and exports active public cards without source references") {
	Harness h;
	const auto alpha = h.create("work", "public", "alpha", "private:absolute-looking-ref");
	h.create("hobby", "sensitive", "beta", "fixture:sensitive", 2);
	const auto old = h.create("work", "public", "old", "fixture:old");
	h.cards.mark_superseded(old.id, alpha.id);
	h.session.execute("INSERT INTO distill_runs(id, source, files_processed, cards_created, cards_merged, skipped, started_at, finished_at, notes) "
		"VALUES ('01STATS', 'memory', 1, 1, 0, 0, 10, 42, '{\"status\":\"completed\",\"error\":null}')");
	const Reply stats = h.get("/api/clone/stats");
	GN_CHECK_EQ(json::stringify(stats.body), std::string(R"({"quadrants":{"work:public":2,"work:sensitive":0,"hobby:public":0,"hobby:sensitive":1},)"
		R"("tiers":{"1":2,"2":1},"lastIngestAt":42,"superseded":1,"retired":0,"discarded":0,"active":2,"total":3,"unresolvedIngestFailures":0})"));
	GN_CHECK_EQ(h.get("/api/clone/export").status, 400);
	const Reply exported = h.get("/api/clone/export?visibility=public");
	GN_CHECK_EQ(ids_in(exported["cards"]), id_list({ &alpha }));
	GN_CHECK(exported["cards"].as_array()[0].find("sourceRef") == nullptr);
	GN_CHECK_EQ(exported["cards"].as_array()[0].find("visibility")->as_string(), std::string("public"));
}

GN_TEST("checks manual public writes and downgrades flagged create or patch content") {
	Harness h;
	const Reply flagged = h.post("/api/clone/cards", card_body("work", "public", "private-marker"));
	GN_CHECK_EQ(flagged.status, 201);
	GN_CHECK_EQ(flagged.text("visibility"), std::string("sensitive"));
	const auto sensitive = h.create("work", "sensitive", "transition", "fixture:transition");
	const Reply promoted = h.patch(sensitive.id, R"({"visibility":"public"})");
	GN_CHECK_EQ(promoted.status, 200);
	GN_CHECK_EQ(promoted.text("visibility"), std::string("public"));
	const auto safe = h.create("work", "public", "safe", "fixture:safe");
	const Reply patched = h.patch(safe.id, R"({"rationale":"private-marker rationale"})");
	GN_CHECK_EQ(patched.status, 200);
	GN_CHECK_EQ(patched.text("visibility"), std::string("sensitive"));
	GN_CHECK_EQ(h.gate.checked.load(), 4);
}

GN_TEST("filters queries by controlled-vocabulary categories and rejects unknown values") {
	Harness h;
	const auto filed = h.create("work", "public", "alpha filed", "fixture:filed", 1, "impl-design");
	h.create("work", "public", "alpha other", "fixture:other", 1, "writing");
	h.create("work", "public", "alpha blank", "fixture:blank");
	const Reply filtered = h.post("/api/clone/query", R"({"text":"alpha","categories":["impl-design","review"],"k":10})");
	GN_CHECK_EQ(filtered.status, 200);
	GN_CHECK_EQ(ids_in(filtered["cards"]), id_list({ &filed }));
	const Reply unknown = h.post("/api/clone/query", R"({"text":"alpha","categories":["not-a-category"]})");
	GN_CHECK_EQ(unknown.status, 400);
	GN_CHECK_EQ(unknown.text("error"), std::string("Unknown categories: not-a-category"));
	GN_CHECK_EQ(h.post("/api/clone/query-batch", R"({"queries":[{"text":"alpha","categories":["not-a-category"]}]})").status, 400);
}

GN_TEST("filters card list and public export by category") {
	Harness h;
	const auto filed = h.create("work", "public", "alpha filed", "fixture:filed", 1, "impl-design");
	h.create("work", "public", "alpha other", "fixture:other", 1, "writing");
	GN_CHECK_EQ(h.listed("?category=impl-design"), id_list({ &filed }));
	GN_CHECK_EQ(h.get("/api/clone/cards?category=not-a-category").status, 400);
	const Reply exported = h.get("/api/clone/export?visibility=public&category=impl-design");
	GN_CHECK_EQ(ids_in(exported["cards"]), id_list({ &filed }));
	GN_CHECK_EQ(exported["cards"].as_array()[0].find("category")->as_string(), std::string("impl-design"));
	GN_CHECK_EQ(h.get("/api/clone/export?visibility=public&category=not-a-category").status, 400);
	GN_CHECK_EQ(h.get("/api/clone/export?visibility=public&catgory=impl-design").status, 400);
}

GN_TEST("lists seeded categories and creates new ones without exposing DELETE") {
	Harness h;
	std::set<std::string> names;
	const Reply listed = h.get("/api/clone/categories");
	for (const Value& category : listed["categories"].as_array()) names.insert(category.find("name")->as_string());
	GN_CHECK(names.contains("general") && names.contains("ops-lifecycle"));
	GN_CHECK_EQ(h.post("/api/clone/categories", R"({"name":"gamedev","description":"Game design judgments"})").status, 201);
	GN_CHECK_EQ(h.post("/api/clone/categories", R"({"name":"gamedev","description":"Duplicate"})").status, 409);
	GN_CHECK_EQ(*h.create("work", "public", "alpha game", "fixture:game", 1, "gamedev").category, std::string("gamedev"));
	GN_CHECK_EQ(h.request("DELETE", "/api/clone/categories").status, 404);
}

GN_TEST("rejects a sensitive-to-public promotion the gate still flags with 409") {
	Harness h;
	const auto flagged = h.create("work", "sensitive", "private-marker content", "fixture:flagged-promotion");
	const Reply rejected = h.patch(flagged.id, R"({"visibility":"public"})");
	GN_CHECK_EQ(rejected.status, 409);
	GN_CHECK(rejected.text("error").contains("cannot be promoted to public"));
	GN_CHECK_EQ(h.get("/api/clone/cards/" + flagged.id).text("visibility"), std::string("sensitive"));
	GN_CHECK(h.cards.list_revisions(flagged.id).empty());
}

GN_TEST("records quadrant and category patches in clone_card_revisions without content") {
	Harness h;
	const auto card = h.create("work", "sensitive", "audited", "fixture:audited");
	GN_CHECK_EQ(h.patch(card.id, R"({"domain":"hobby","changedBy":"cli"})").status, 200);
	GN_CHECK_EQ(h.patch(card.id, R"({"category":"workflow"})").status, 200);
	GN_CHECK_EQ(h.patch(card.id, R"({"rationale":"updated rationale"})").status, 200);
	GN_CHECK_EQ(h.patch(card.id, R"({"category":"not-a-category"})").status, 400);
	const auto revisions = h.cards.list_revisions(card.id);
	GN_CHECK_EQ(revisions.size(), std::size_t{ 2 });
	GN_CHECK_EQ(revisions[0].changed_fields, list_of({ "domain" }));
	GN_CHECK_EQ(revisions[0].changed_by, std::string("cli"));
	GN_CHECK_EQ(revisions[1].changed_fields, list_of({ "category" }));
	GN_CHECK_EQ(revisions[1].changed_by, std::string("api"));
}

GN_TEST("sorts the card list by created time or confidence in both directions") {
	Harness h;
	const auto first = h.create("work", "public", "alpha first", "fixture:first");
	const auto second = h.create("work", "public", "alpha second", "fixture:second");
	const auto third = h.create("work", "public", "alpha third", "fixture:third");
	GN_CHECK_EQ(h.patch(first.id, R"({"confidence":0.5})").status, 200);
	GN_CHECK_EQ(h.patch(second.id, R"({"confidence":0.1})").status, 200);
	GN_CHECK_EQ(h.patch(third.id, R"({"confidence":0.9})").status, 200);
	int at = 1000;
	for (const auto* card : { &first, &second, &third }) {
		h.session.execute("UPDATE clone_cards SET created_at = " + std::to_string(at++) + " WHERE id = '" + card->id + "'");
	}
	GN_CHECK_EQ(h.listed("?sort=createdAt&order=asc"), id_list({ &first, &second, &third }));
	GN_CHECK_EQ(h.listed("?sort=createdAt&order=desc"), id_list({ &third, &second, &first }));
	GN_CHECK_EQ(h.listed("?sort=confidence&order=desc"), id_list({ &third, &first, &second }));
	GN_CHECK_EQ(h.listed("?sort=confidence&order=asc"), id_list({ &second, &first, &third }));
	GN_CHECK_EQ(h.listed("?limit=10"), id_list({ &third, &second, &first }));
}

GN_TEST("invalidates a hot card list after another connection changes a card") {
	Harness h;
	const auto card = h.create("work", "public", "cached", "fixture:cached-external");
	GN_CHECK_EQ(h.listed(), id_list({ &card }));
	GN_CHECK_EQ(h.listed(), id_list({ &card }));
	h.session.execute("UPDATE clone_cards SET retired_at = 2000, updated_at = 2000 WHERE id = '" + card.id + "'");
	GN_CHECK(h.listed().empty());
}

GN_TEST("hides superseded cards from the list unless includeSuperseded is requested") {
	Harness h;
	const auto replacement = h.create("work", "public", "alpha new", "fixture:new");
	const auto retired = h.create("work", "public", "alpha old", "fixture:retired");
	h.cards.mark_superseded(retired.id, replacement.id);
	GN_CHECK_EQ(h.listed(), id_list({ &replacement }));
	GN_CHECK_EQ(sorted(h.listed("?includeSuperseded=true")), sorted(id_list({ &replacement, &retired })));
}

GN_TEST("lists discarded cards only on includeDiscarded and refuses feedback on them") {
	Harness h;
	const auto kept = h.create("work", "public", "alpha kept", "fixture:kept");
	domain::CreateCardInput input;
	input.domain = "work";
	input.visibility = "public";
	input.situation = "alpha unanswered situation";
	input.judgment = "alpha unanswered judgment";
	input.rationale = "alpha unanswered rationale";
	input.confidence = 0.9;
	input.source_ref = "claude-jsonl:p/s.jsonl#card-sha256-x";
	input.source_tier = 2;
	input.discard_reason = "ended-session";
	const auto discarded = h.cards.save_with_embedding(input);
	GN_CHECK_EQ(h.listed("?limit=10"), id_list({ &kept }));
	GN_CHECK_EQ(sorted(h.listed("?limit=10&includeDiscarded=true")), sorted(id_list({ &kept, &discarded })));
	GN_CHECK_EQ(ids_in(h.get("/api/clone/export?visibility=public")["cards"]), id_list({ &kept }));
	GN_CHECK_EQ(h.get("/api/clone/cards/" + discarded.id).text("discardReason"), std::string("ended-session"));
	GN_CHECK_EQ(h.post("/api/clone/cards/" + discarded.id + "/feedback", R"({"rating":"good"})").status, 409);
}

GN_TEST("retires a card through PATCH and keeps it out of the list, the public export and query results") {
	Harness h;
	const auto kept = h.create("work", "public", "alpha kept", "fixture:kept");
	const auto target = h.create("work", "public", "alpha stale", "fixture:stale");
	const auto exported = [&] { return sorted(ids_in(h.get("/api/clone/export?visibility=public")["cards"])); };
	const Reply retired = h.patch(target.id, R"({"retired":true,"changedBy":"ui"})");
	GN_CHECK_EQ(retired.status, 200);
	GN_CHECK(retired.number("retiredAt") > 0);
	GN_CHECK_EQ(h.listed("?limit=10"), id_list({ &kept }));
	GN_CHECK_EQ(sorted(h.listed("?limit=10&includeRetired=true")), sorted(id_list({ &kept, &target })));
	GN_CHECK_EQ(exported(), id_list({ &kept }));
	GN_CHECK_EQ(ids_in(h.post("/api/clone/query", R"({"text":"alpha","k":5})")["cards"]), id_list({ &kept }));
	GN_CHECK_EQ(h.get("/api/clone/cards/" + target.id).number("retiredAt"), retired.number("retiredAt"));
	const Reply reactivated = h.patch(target.id, R"({"retired":false,"changedBy":"ui"})");
	GN_CHECK(reactivated["retiredAt"].is_null());
	GN_CHECK_EQ(sorted(h.listed("?limit=10")), sorted(id_list({ &kept, &target })));
	GN_CHECK_EQ(exported(), sorted(id_list({ &kept, &target })));
}

GN_TEST("returns the supersede chain in both directions") {
	Harness h;
	const auto oldest = h.create("work", "public", "alpha oldest", "fixture:oldest");
	const auto middle = h.create("work", "public", "alpha middle", "fixture:middle");
	const auto newest = h.create("work", "public", "alpha newest", "fixture:newest");
	const auto sibling = h.create("work", "public", "alpha sibling", "fixture:sibling");
	h.cards.mark_superseded(oldest.id, middle.id);
	h.cards.mark_superseded(sibling.id, middle.id);
	h.cards.mark_superseded(middle.id, newest.id);
	const Reply chain = h.get("/api/clone/cards/" + middle.id + "/supersede-chain");
	GN_CHECK_EQ(chain.status, 200);
	GN_CHECK_EQ(chain["card"].find("id")->as_string(), middle.id);
	GN_CHECK_EQ(sorted(ids_in(chain["supersedes"])), sorted(id_list({ &oldest, &sibling })));
	GN_CHECK_EQ(ids_in(chain["supersededBy"]), id_list({ &newest }));
	const Reply leaf = h.get("/api/clone/cards/" + newest.id + "/supersede-chain");
	GN_CHECK_EQ(sorted(ids_in(leaf["supersedes"])), sorted(id_list({ &middle, &oldest, &sibling })));
	GN_CHECK(leaf["supersededBy"].as_array().empty());
	GN_CHECK_EQ(h.get("/api/clone/cards/does-not-exist/supersede-chain").status, 404);
}

GN_TEST("card feedback: records a rating and returns the running summary") {
	Harness h;
	const auto card = h.create("work", "public", "alpha", "fixture:feedback-1");
	const std::string path = "/api/clone/cards/" + card.id;
	const Reply recorded = h.post(path + "/feedback", R"({"rating":"great","source":"test"})");
	GN_CHECK_EQ(recorded.status, 201);
	GN_CHECK_EQ(number_at(recorded["summary"], "great"), 1.0);
	GN_CHECK(!recorded["archived"].as_bool());
	GN_CHECK_EQ(number_at(h.get(path)["feedback"], "great"), 1.0);
	GN_CHECK_EQ(number_at(*h.get("/api/clone/cards?includeRetired=true")["cards"].as_array().at(0).find("feedback"), "great"), 1.0);
	GN_CHECK(!h.get(path + "/feedback")["archivedByFeedback"].as_bool());
	GN_CHECK_EQ(h.post("/api/clone/cards/missing/feedback", R"({"rating":"poor"})").status, 404);
}

GN_TEST("card feedback: archives a card whose poor ratings pass the threshold and drops it from query") {
	Harness h;
	const auto card = h.create("work", "public", "alpha", "fixture:feedback-3");
	const std::string path = "/api/clone/cards/" + card.id + "/feedback";
	h.post(path, R"({"rating":"poor"})");
	h.post(path, R"({"rating":"poor"})");
	GN_CHECK(h.post(path, R"({"rating":"poor"})")["archived"].as_bool());
	GN_CHECK(h.get(path)["archivedByFeedback"].as_bool());
	GN_CHECK(h.post("/api/clone/query", R"({"text":"alpha","k":8})")["cards"].as_array().empty());
}

GN_TEST("card feedback: refuses a public-only caller that sends a sensitive card id, and keeps the note out of other views") {
	Harness h;
	const auto sensitive = h.create("work", "sensitive", "alpha", "fixture:feedback-4");
	GN_CHECK_EQ(h.post("/api/clone/cards/" + sensitive.id + "/feedback", R"({"rating":"poor","publicOnly":true})").status, 403);
	const auto card = h.create("work", "public", "alpha", "fixture:feedback-5");
	GN_CHECK_EQ(h.post("/api/clone/cards/" + card.id + "/feedback", R"({"rating":"poor","note":"secret-note-marker"})").status, 201);
	for (const std::string& url : { std::string("/api/clone/export?visibility=public"), std::string("/api/clone/cards"), "/api/clone/cards/" + card.id }) {
		GN_CHECK(!json::stringify(h.get(url).body).contains("secret-note-marker"));
	}
}

GN_TEST("judgment outcome: reads existing cards with a null outcome and seat") {
	Harness h;
	const auto card = h.create("work", "public", "alpha", "fixture:outcome-1");
	const Reply detail = h.get("/api/clone/cards/" + card.id);
	GN_CHECK(detail["outcome"].is_null() && detail["seat"].is_null());
	const Value listed = h.get("/api/clone/cards")["cards"].as_array().at(0);
	GN_CHECK(listed.find("outcome")->is_null() && listed.find("seat")->is_null());
	const Reply single = h.get("/api/clone/cards/" + card.id + "/outcome");
	GN_CHECK_EQ(single.status, 200);
	GN_CHECK_EQ(json::stringify(single.body), std::string(R"({"outcome":null})"));
}

GN_TEST("judgment outcome: stores an outcome via PUT and shows it on the card DTO") {
	Harness h;
	const auto card = h.create("work", "public", "alpha", "fixture:outcome-2");
	const std::string path = "/api/clone/cards/" + card.id;
	const Reply stored = h.request("PUT", path + "/outcome", OUTCOME_BODY);
	GN_CHECK_EQ(stored.status, 200);
	GN_CHECK_EQ(stored.text("cardId"), card.id);
	GN_CHECK_EQ(stored.text("recordedVia"), std::string("api"));
	GN_CHECK(stored.number("recordedAt") > 0);
	GN_CHECK_EQ(h.get(path)["outcome"].find("recordedBy")->as_string(), std::string("neco"));
	const Reply rewritten = h.request("PUT", path + "/outcome", MISMATCH_BODY);
	GN_CHECK_EQ(rewritten.text("verdict"), std::string("mismatch"));
	GN_CHECK_EQ(rewritten.text("recordedVia"), std::string("ui"));
	GN_CHECK_EQ(h.request("PUT", "/api/clone/cards/missing/outcome", OUTCOME_BODY).status, 404);
	GN_CHECK_EQ(h.get("/api/clone/cards/missing/outcome").status, 404);
}

GN_TEST("judgment outcome: returns per-seat match rates and validates the query") {
	Harness h;
	const auto seated = h.create("work", "public", "alpha", "fixture:outcome-4");
	const auto other = h.create("work", "public", "bravo", "fixture:outcome-5");
	GN_CHECK_EQ(h.post("/api/clone/seat-proposals/generate", R"({"limit":10})").number("proposed"), 2.0);
	GN_CHECK_EQ(h.post("/api/clone/seat-proposals/" + seated.id + "/decision", R"({"action":"confirm","decidedBy":"neco"})").status, 200);
	h.request("PUT", "/api/clone/cards/" + seated.id + "/outcome", OUTCOME_BODY);
	h.request("PUT", "/api/clone/cards/" + other.id + "/outcome", MISMATCH_BODY);
	const Reply all = h.get("/api/clone/stats/outcome");
	GN_CHECK_EQ(all.number("total"), 2.0);
	GN_CHECK_EQ(all.number("matchRate"), 0.5);
	const auto& by_seat = all["bySeat"].as_array();
	GN_CHECK_EQ(by_seat.size(), std::size_t{ 2 });
	GN_CHECK_EQ(by_seat[0].find("seat")->as_string(), std::string("architecture"));
	GN_CHECK(by_seat[1].find("seat")->is_null());
	const Reply architecture = h.get("/api/clone/stats/outcome?seat=architecture&from=0&to=2999-01-01");
	GN_CHECK_EQ(architecture.number("total"), 1.0);
	GN_CHECK_EQ(architecture.number("matchRate"), 1.0);
	GN_CHECK_EQ(h.get("/api/clone/stats/outcome?seat=ceo").status, 400);
	GN_CHECK_EQ(h.get("/api/clone/stats/outcome?from=5&to=1").status, 400);
}

GN_TEST("judgment seats: proposes seats and only a human decision tags the card") {
	Harness h;
	const auto card = h.create("work", "public", "alpha", "fixture:seat-1");
	const Reply generated = h.post("/api/clone/seat-proposals/generate", R"({"limit":5})");
	GN_CHECK_EQ(json::stringify(generated.body), std::string(R"({"scanned":1,"proposed":1,"failed":0})"));
	const Reply listed = h.get("/api/clone/seat-proposals?status=proposed");
	GN_CHECK_EQ(listed["proposals"].as_array().at(0).find("proposedSeat")->as_string(), std::string("architecture"));
	GN_CHECK(h.get("/api/clone/cards/" + card.id)["seat"].is_null());
	const std::string decision = "/api/clone/seat-proposals/" + card.id + "/decision";
	const Reply confirmed = h.post(decision, R"({"action":"confirm","seat":"devops","decidedBy":"neco"})");
	GN_CHECK_EQ(confirmed.status, 200);
	GN_CHECK_EQ(confirmed.text("status"), std::string("confirmed"));
	GN_CHECK_EQ(confirmed.text("decidedSeat"), std::string("devops"));
	GN_CHECK_EQ(h.get("/api/clone/cards/" + card.id).text("seat"), std::string("devops"));
	GN_CHECK_EQ(h.post(decision, R"({"action":"reject","decidedBy":"neco"})").status, 409);
}

GN_TEST("judgment seats: rejects unknown seats and decisions without a proposal") {
	Harness h;
	const auto card = h.create("work", "public", "alpha", "fixture:seat-2");
	const std::string decision = "/api/clone/seat-proposals/" + card.id + "/decision";
	GN_CHECK_EQ(h.post(decision, R"({"action":"confirm","seat":"ceo","decidedBy":"neco"})").status, 400);
	GN_CHECK_EQ(h.post(decision, R"({"action":"confirm","decidedBy":"neco"})").status, 409);
	GN_CHECK_EQ(h.post("/api/clone/seat-proposals/missing/decision", R"({"action":"reject","decidedBy":"neco"})").status, 404);
}

//C++ 版で足したケース
GN_TEST("行動ログからの案の経路: 案の無いカードの確定は 409、無いカードは 404、一覧と当たり具合は空から始まる") {
	Harness h;
	const auto card = h.create("work", "public", "alpha", "fixture:proposal-1");
	const std::string decision = R"({"action":"confirm","by":"neco","via":"api"})";
	GN_CHECK_EQ(h.post("/api/clone/outcome-proposals/" + card.id + "/decision", decision).status, 409);
	GN_CHECK_EQ(h.post("/api/clone/outcome-proposals/missing/decision", decision).status, 404);
	GN_CHECK_EQ(json::stringify(h.get("/api/clone/outcome-proposals").body), std::string(R"({"proposals":[]})"));
	GN_CHECK_EQ(json::stringify(h.get("/api/clone/stats/outcome-proposals").body),
		std::string(R"({"proposed":0,"confirmed":0,"corrected":0,"rejected":0,"unknown":0})"));
}

GN_TEST("別々のスレッドから同時に呼んでも、接続を使い切らない。断るのは数を超えた長い呼び出しだけ") {
	Harness h;
	const auto card = h.create("work", "public", "alpha", "fixture:parallel");
	std::mutex mutex;
	std::vector<int> statuses;
	{
		std::vector<std::jthread> threads;
		for (int i = 0; i < 12; ++i) {
			threads.emplace_back([&, i] {
				for (int round = 0; round < 5; ++round) {
					const int status = (i % 3 == 0 ? h.get("/api/clone/cards/" + card.id)
						: i % 3 == 1 ? h.post("/api/clone/cards/" + card.id + "/feedback", R"({"rating":"good"})")
									 : h.post("/api/clone/seat-proposals/generate", "{}")).status;
					const std::scoped_lock lock(mutex);
					statuses.push_back(status);
					if (i % 3 != 2) GN_CHECK(status != 503);
				}
			});
		}
	}
	GN_CHECK_EQ(statuses.size(), std::size_t{ 60 });
	for (const int status : statuses) GN_CHECK(status == 200 || status == 201 || status == 503);
	GN_CHECK_EQ(number_at(h.get("/api/clone/cards/" + card.id)["feedback"], "good"), 20.0);
	GN_CHECK(h.warnings.empty());
}

GN_TEST("長い呼び出しが 2 つ動いている間、3 つ目の追加・訂正・提案づくり・回答は待たせずに 503。短い呼び出しは通る") {
	Harness h;
	const auto card = h.create("work", "sensitive", "alpha", "fixture:busy");
	std::latch started(2);
	std::promise<void> release;
	const std::shared_future<void> released = release.get_future().share();
	h.gate.during_check = [&] {
		started.count_down();
		released.wait();
	};
	std::vector<std::future<int>> running;
	for (const char* text : { "beta", "gamma" }) {
		running.push_back(std::async(std::launch::async, [&h, text] { return h.post("/api/clone/cards", card_body("work", "public", text)).status; }));
	}
	started.wait();
	//断る確認が投げても、待っている 2 つを必ず終わらせる
	std::vector<int> refused;
	refused.push_back(h.post("/api/clone/cards", card_body("work", "sensitive", "delta")).status);
	refused.push_back(h.patch(card.id, R"({"judgment":"changed"})").status);
	refused.push_back(h.post("/api/clone/seat-proposals/generate", "{}").status);
	refused.push_back(h.post("/api/clone/questions/missing/answer", R"({"text":"x"})").status);
	const int retired = h.patch(card.id, R"({"retired":true})").status;
	const int read = h.get("/api/clone/cards/" + card.id).status;
	release.set_value();
	std::vector<int> finished;
	for (auto& task : running) finished.push_back(task.get());
	for (const int status : refused) GN_CHECK_EQ(status, 503);
	GN_CHECK_EQ(retired, 200);
	GN_CHECK_EQ(read, 200);
	for (const int status : finished) GN_CHECK_EQ(status, 201);
	h.gate.during_check = {};
	GN_CHECK_EQ(h.post("/api/clone/cards", card_body("work", "public", "delta")).status, 201);
}

GN_TEST_MAIN()
