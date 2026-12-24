// Domain: elegantia-route
//test/elegantia/quality-router.test.ts の移植 (PostgreSQL 版の outbox で組む、W4b-3b)
#include <atomic>
#include <deque>
#include <optional>
#include <string>
#include <thread>
#include <variant>
#include <vector>

#include "cards/pg_card_repository.hpp"
#include "check.hpp"
#include "elegantia/pg_elegantia_outbox.hpp"
#include "elegantia/quality_router.hpp"
#include "pg/values.hpp"
#include "pg_migrated_session.hpp"

using namespace gn::elegantia;

namespace {

int ref_seq = 0;

gn::domain::CreateCardInput input() {
	gn::domain::CreateCardInput in;
	in.domain = "work";
	in.visibility = "public";
	in.situation = "A list API refetches the whole upstream catalogue on every call";
	in.judgment = "Cache the upstream list and refresh it in the background";
	in.rationale = "Per-request upstream fetches push responses past one second";
	in.confidence = 0.8;
	in.source_ref = "memory:fixture.md#elegantia-" + std::to_string(++ref_seq);
	in.source_tier = 1;
	return in;
}

struct ClassifierError : std::runtime_error {
	ClassifierError() : std::runtime_error("backend down") {}
};

//答えを順に返す判定 (Error の代わりに nullopt で投げる)
class ScriptedClassifier final : public gn::classify::Classifier {
public:
	std::vector<gn::classify::NoulRequest> requests;
	std::deque<std::optional<double>> answers;

	gn::classify::NoulJudgment noul(const gn::classify::NoulRequest& request) override {
		requests.push_back(request);
		if (answers.empty()) throw std::runtime_error("no answer");
		const std::optional<double> answer = answers.front();
		answers.pop_front();
		if (!answer.has_value()) throw ClassifierError();
		return { .yes = *answer >= request.threshold, .probability = *answer };
	}
	gn::classify::ChoiceJudgment choice(const gn::classify::ChoiceRequest&) override { throw std::logic_error("unused"); }
};

class RecordingSink final : public ElegantiaAntipatternSink {
public:
	std::vector<ElegantiaAntipatternInput> sent;
	int failures = 0;

	ElegantiaRegistration register_antipattern(const ElegantiaAntipatternInput& payload) override {
		if (failures > 0) {
			failures -= 1;
			throw ElegantiaRequestError("Elegantia /api/antipatterns answered HTTP 503");
		}
		sent.push_back(payload);
		return { .id = "AP-G-" + std::to_string(sent.size()), .created = true };
	}
};

struct OutboxState {
	std::string state;
	std::int64_t attempts = 0;
	std::optional<std::string> last_error;
	std::optional<std::string> elegantia_id;
	std::optional<double> probability;
};

struct Fixture : gn::test::PgMigratedSession {
	int id = 0;
	std::int64_t now = 1'000;
	gn::cards::PgCardRepository cards{ session, { [this] { return "card-" + std::to_string(++id); }, [this] { return ++now; } } };
	std::atomic<std::int64_t> outbox_now{ 1'000'000 };
	PgElegantiaOutbox outbox{ *pool, [this] { return ++outbox_now; } };
	ScriptedClassifier classifier;
	std::shared_ptr<RecordingSink> sink = std::make_shared<RecordingSink>();
	std::vector<std::string> warnings;

	ElegantiaQualityRouter router() {
		return ElegantiaQualityRouter({
			.card_by_id = [this](const std::string& card_id) { return cards.get_by_id(card_id); },
			.outbox = outbox,
			.classifier = classifier,
			.sink = sink,
			.threshold = 0.7,
			.max_per_run = 50,
			.warning_sink = [this](const std::string& message) { warnings.push_back(message); },
		});
	}

	std::optional<OutboxState> row(const std::string& card_id) {
		gn::pg::Params params;
		params.text(card_id);
		const auto rows = session.query("SELECT state, attempts, last_error, elegantia_id, probability FROM elegantia_outbox WHERE card_id = $1", params.views());
		if (rows.empty()) return std::nullopt;
		OutboxState state;
		state.state = gn::pg::required_text(rows[0], 0, "state");
		state.attempts = gn::pg::required_int(rows[0], 1, "attempts");
		state.last_error = gn::pg::optional_text(rows[0], 2, "last_error");
		state.elegantia_id = gn::pg::optional_text(rows[0], 3, "elegantia_id");
		if (rows[0][4].has_value()) state.probability = gn::pg::required_double(rows[0], 4, "probability");
		return state;
	}

	std::string joined_warnings() const {
		std::string joined;
		for (const auto& warning : warnings) joined += warning + "\n";
		return joined;
	}
};

using Stats = gn::ingest::IngestElegantiaStats;

}

GN_TEST("registers quality-standard cards and keeps rejected ones only in Genius") {
	Fixture f;
	const auto standard = f.cards.create(input());
	auto personal_input = input();
	personal_input.judgment = "Take Friday off this week";
	const auto personal = f.cards.create(personal_input);
	auto route = f.router();
	route.on_card_saved(standard);
	route.on_card_saved(personal);
	f.classifier.answers = { 0.9, 0.2 };

	GN_CHECK(route.flush() == (Stats{ .registered = 1, .failed = 0 }));

	GN_CHECK_EQ(f.classifier.requests.size(), std::size_t{ 2 });
	for (const auto& request : f.classifier.requests) {
		GN_CHECK(request.purpose == gn::classify::ClassifyPurpose::quality_route);
		GN_CHECK(request.disclosure == gn::classify::Disclosure::public_);
		GN_CHECK_EQ(request.threshold, 0.7);
		const gn::json::Value* rationale = request.evidence.find("rationale");
		GN_CHECK(rationale != nullptr && rationale->as_string() == standard.rationale);
		GN_CHECK(request.evidence.find("source_ref") == nullptr && request.evidence.find("sourceRef") == nullptr);
	}
	GN_CHECK_EQ(f.sink->sent.size(), std::size_t{ 1 });
	GN_CHECK_EQ(f.sink->sent[0].source_ref, "genius:card:" + standard.id);
	const auto sent = f.row(standard.id);
	GN_CHECK(sent.has_value() && sent->state == "sent" && sent->elegantia_id == std::optional<std::string>("AP-G-1"));
	const auto rejected = f.row(personal.id);
	GN_CHECK(rejected.has_value() && rejected->state == "rejected" && rejected->probability == std::optional<double>(0.2));
	//どちらのカードも、送り先の結果に関わらず Genius に残る
	GN_CHECK(f.cards.get_by_id(standard.id).has_value());
	GN_CHECK(f.cards.get_by_id(personal.id).has_value());
	GN_CHECK(route.flush() == (Stats{ .registered = 0, .failed = 0 }));
}

GN_TEST("never classifies or sends sensitive cards") {
	Fixture f;
	auto sensitive_input = input();
	sensitive_input.visibility = "sensitive";
	const auto sensitive = f.cards.create(sensitive_input);
	auto route = f.router();
	route.on_card_saved(sensitive);

	GN_CHECK(route.flush() == (Stats{ .registered = 0, .failed = 0 }));
	GN_CHECK(f.classifier.requests.empty());
	GN_CHECK(f.sink->sent.empty());
	GN_CHECK(!f.row(sensitive.id).has_value());
}

GN_TEST("skips a queued card that turned sensitive before the flush") {
	Fixture f;
	const auto card = f.cards.create(input());
	auto route = f.router();
	route.on_card_saved(card);
	gn::domain::CardPatch patch;
	patch.visibility = "sensitive";
	f.cards.update(card.id, patch);

	GN_CHECK(route.flush() == (Stats{ .registered = 0, .failed = 0 }));
	GN_CHECK(f.classifier.requests.empty());
	GN_CHECK(f.row(card.id)->state == "skipped");
}

GN_TEST("records send failures and resends on the next flush without reclassifying") {
	Fixture f;
	const auto card = f.cards.create(input());
	auto route = f.router();
	route.on_card_saved(card);
	f.classifier.answers = { 0.95 };
	f.sink->failures = 1;

	GN_CHECK(route.flush() == (Stats{ .registered = 0, .failed = 1 }));
	const auto failed = f.row(card.id);
	GN_CHECK(failed->state == "pending-send");
	GN_CHECK_EQ(failed->attempts, std::int64_t{ 1 });
	GN_CHECK(failed->last_error == std::optional<std::string>("send: ElegantiaRequestError"));
	GN_CHECK(f.joined_warnings().find("HTTP 503") != std::string::npos);

	GN_CHECK(route.flush() == (Stats{ .registered = 1, .failed = 0 }));
	GN_CHECK_EQ(f.classifier.requests.size(), std::size_t{ 1 });
	const auto sent = f.row(card.id);
	GN_CHECK(sent->state == "sent" && !sent->last_error.has_value());
}

GN_TEST("keeps a card pending when classification fails and retries it later") {
	Fixture f;
	const auto card = f.cards.create(input());
	auto route = f.router();
	route.on_card_saved(card);
	f.classifier.answers = { std::nullopt };

	GN_CHECK(route.flush() == (Stats{ .registered = 0, .failed = 1 }));
	const auto pending = f.row(card.id);
	GN_CHECK(pending->state == "pending-classify");
	GN_CHECK_EQ(pending->attempts, std::int64_t{ 1 });
	GN_CHECK(f.joined_warnings().find("backend down") == std::string::npos);
	GN_CHECK(f.joined_warnings().find("classify failed for card " + card.id + " (ClassifierError); will retry") != std::string::npos);

	f.classifier.answers = { 0.8 };
	GN_CHECK(route.flush() == (Stats{ .registered = 1, .failed = 0 }));
}

GN_TEST("queues a card once even when it is saved again") {
	Fixture f;
	const auto card = f.cards.create(input());
	auto route = f.router();
	route.on_card_saved(card);
	f.classifier.answers = { 0.9 };
	(void)route.flush();
	route.on_card_saved(card);

	GN_CHECK(route.flush() == (Stats{ .registered = 0, .failed = 0 }));
	GN_CHECK_EQ(f.sink->sent.size(), std::size_t{ 1 });
}

//以下は C++ 版で足したケース

GN_TEST("lists pending rows oldest first up to the limit and fails on a missing row") {
	Fixture f;
	f.outbox.enqueue(f.cards.create(input()).id);
	f.outbox.enqueue(f.cards.create(input()).id);
	f.outbox.enqueue(f.cards.create(input()).id);
	const auto first_two = f.outbox.list_pending(2);
	GN_CHECK(first_two == (std::vector<ElegantiaOutboxRow>{
		{ .card_id = "card-1", .state = "pending-classify", .attempts = 0 },
		{ .card_id = "card-2", .state = "pending-classify", .attempts = 0 },
	}));
	f.outbox.mark_classified("card-1", true, 0.9);
	f.outbox.mark_classified("card-2", false, 0.1);
	const auto pending = f.outbox.list_pending(10);
	GN_CHECK(pending == (std::vector<ElegantiaOutboxRow>{
		{ .card_id = "card-1", .state = "pending-send", .attempts = 0 },
		{ .card_id = "card-3", .state = "pending-classify", .attempts = 0 },
	}));
	GN_CHECK_THROWS_WITH(f.outbox.mark_skipped("card-404"), ElegantiaOutboxRowMissing, "card-404");
	GN_CHECK_THROWS_WITH(f.outbox.list_pending(0), std::out_of_range, "limit");
}

GN_TEST("cuts last_error to 200 UTF-16 units") {
	Fixture f;
	const auto card = f.cards.create(input());
	f.outbox.enqueue(card.id);
	f.outbox.record_failure(card.id, ElegantiaOutboxStage::classify, std::string(300, 'x'));
	const auto failed = f.row(card.id);
	GN_CHECK_EQ(failed->last_error->size(), std::size_t{ 200 });
	GN_CHECK(failed->last_error->starts_with("classify: xxx"));
}

GN_TEST("serializes flushes from concurrent ingest runs so a row is classified once") {
	Fixture f;
	for (int i = 0; i < 5; ++i) f.outbox.enqueue(f.cards.create(input()).id);
	f.classifier.answers = { 0.9, 0.9, 0.9, 0.9, 0.9 };
	//カードの読み直しは Session を使うので、同時に走る flush どうしで共有しないように別の接続で読む
	ElegantiaQualityRouter route({
		.card_by_id = [&f](const std::string& card_id) {
			gn::pg::Session own(*f.pool);
			gn::cards::PgCardRepository repository(own);
			return repository.get_by_id(card_id);
		},
		.outbox = f.outbox,
		.classifier = f.classifier,
		.sink = f.sink,
		.threshold = 0.7,
		.max_per_run = 50,
		.warning_sink = [](const std::string&) {},
	});
	Stats left;
	Stats right;
	std::thread a([&] { left = route.flush(); });
	std::thread b([&] { right = route.flush(); });
	a.join();
	b.join();
	GN_CHECK_EQ(left.registered + right.registered, std::int64_t{ 5 });
	GN_CHECK_EQ(f.classifier.requests.size(), std::size_t{ 5 });
	GN_CHECK_EQ(f.sink->sent.size(), std::size_t{ 5 });
}

GN_TEST("requires a card lookup and a sink") {
	Fixture f;
	GN_CHECK_THROWS_WITH(ElegantiaQualityRouter({ .card_by_id = {}, .outbox = f.outbox, .classifier = f.classifier, .sink = f.sink, .threshold = 0.7,
							 .max_per_run = 1, .warning_sink = {} }),
		std::invalid_argument, "card_by_id");
	GN_CHECK_THROWS_WITH(ElegantiaQualityRouter({ .card_by_id = [](const std::string&) { return std::optional<gn::domain::CloneCard>{}; }, .outbox = f.outbox,
							 .classifier = f.classifier, .sink = nullptr, .threshold = 0.7, .max_per_run = 1, .warning_sink = {} }),
		std::invalid_argument, "sink");
}

GN_TEST_MAIN()
