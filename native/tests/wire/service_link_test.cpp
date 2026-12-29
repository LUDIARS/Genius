// Domain: service-link
//サービス間の接続を、本物の Node と使い捨ての鍵で通す。相手の Cernere だけは偽物
#include <chrono>
#include <condition_variable>
#include <future>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "api/fake_services.hpp"
#include "check.hpp"
#include "embedding/types.hpp"
#include "wire/contract.hpp"
#include "wire/fake_cernere.hpp"
#include "wire/reads.hpp"
#include "wire/service_link.hpp"

using namespace gn;
using portus::Json;

namespace {

constexpr auto SEARCH = static_cast<std::uint16_t>(wire::OperationNumber::card_search);
constexpr auto STATS = static_cast<std::uint16_t>(wire::OperationNumber::service_stats_read);

struct Log {
	std::mutex mutex;
	std::string text;
	log::WarningSink sink() {
		return [this](const std::string& line) {
			const std::scoped_lock lock(mutex);
			text += line + "\n";
		};
	}
	std::string all() {
		const std::scoped_lock lock(mutex);
		return text;
	}
};

struct Fixture {
	Log log;
	test::FakeApi fake;
	api::ApiServices services = fake.services();
	const test::ThrowawayKey key;
	test::FakeCernere cernere{ key.fingerprint() };
	const std::string local_name = test::unique_name("genius");
	std::unique_ptr<wire::ServiceLink> link;

	void open() {
		wire::ServiceLinkOptions options{ .config = { .private_key_pem = key.pem(),
											  .cernere_keys = { cernere.fingerprint() },
											  .cernere_url = "",
											  .client_id = cernere.client_id,
											  .client_secret = cernere.client_secret },
			.operations = wire::read_operations(services, log.sink()),
			.workers = wire::READ_WORKERS,
			.log = log.sink(),
			.local_name = local_name,
			.cernere_local_name = cernere.local_name };
		link = std::make_unique<wire::ServiceLink>(std::move(options));
	}
	test::Caller caller(const std::string& service) const { return { service, key.fingerprint(), local_name }; }
	celeritas::Outgoing request(const test::Caller& from, std::uint16_t operation, const Json& params) const {
		return { .operation = operation, .contract_version = wire::CONTRACT_VERSION,
			.service_auth = cernere.token(from.service, "genius", from.key.fingerprint()), .params = test::encoded(params) };
	}
};

int code(const celeritas::Answer& answer) { return answer.refused ? answer.refused->code : -1; }
int number(wire::ErrorCode value) { return static_cast<int>(value); }

}

GN_TEST("登録した相手は、HTTP の口と同じ検索の答えと件数を受け取る") {
	Fixture f;
	const test::Caller concordia = f.caller("concordia");
	const test::Caller memoria = f.caller("memoria");
	f.cernere.allow("concordia", concordia.key.fingerprint());
	f.cernere.allow("memoria", memoria.key.fingerprint());
	f.open();
	GN_CHECK_EQ(f.link->key_sha256(), f.key.fingerprint());

	const Json query = Json::object({ { "text", " 判断 " }, { "categories", Json::array({ "general" }) }, { "k", 6 } });
	const celeritas::Answer found = concordia.call_once_known(f.request(concordia, SEARCH, query));
	GN_CHECK(found.body.has_value());
	const Json& card = found.body->at("cards").items().at(0);
	GN_CHECK_EQ(card.at("id").as_string(), std::string("full"));
	GN_CHECK_EQ(card.at("judgment").as_string(), std::string("judgment"));
	GN_CHECK_EQ(card.at("scorePpm").as_number(), 123457.0);
	GN_CHECK_EQ(card.at("confidencePpm").as_number(), 100000.0);
	GN_CHECK(card.find("score") == nullptr && card.find("confidence") == nullptr);
	GN_CHECK_EQ(found.body->at("tookMs").as_number(), 2.0);
	GN_CHECK_EQ(f.fake.calls.back().find("input")->as_array().at(0).find("text")->as_string(), std::string("判断"));

	const celeritas::Answer stats = memoria.call_once_known(f.request(memoria, STATS, Json::object()));
	GN_CHECK(stats.body.has_value());
	GN_CHECK_EQ(stats.body->at("total").as_number(), 10.0);
	GN_CHECK_EQ(stats.body->at("unresolvedIngestFailures").as_number(), 7.0);
	GN_CHECK_EQ(f.cernere.sessions(), 1);
}

GN_TEST("使う相手でない、資格が違う、版が違う、入力が違う要求を、別々の番号で断る") {
	Fixture f;
	const test::Caller concordia = f.caller("concordia");
	f.cernere.allow("concordia", concordia.key.fingerprint());
	f.open();
	GN_CHECK_EQ(code(concordia.call_once_known(f.request(concordia, STATS, Json::object()))), number(wire::ErrorCode::forbidden));

	const Json query = Json::object({ { "text", "a" } });
	celeritas::Outgoing request = f.request(concordia, SEARCH, query);
	request.service_auth = f.cernere.token("concordia", "memoria", concordia.key.fingerprint());
	GN_CHECK_EQ(code(concordia.call(request)), number(wire::ErrorCode::unauthenticated));
	request.service_auth = f.cernere.token("memoria", "genius", concordia.key.fingerprint());
	GN_CHECK_EQ(code(concordia.call(request)), number(wire::ErrorCode::unauthenticated));
	request.service_auth = f.cernere.token("concordia", "genius", f.key.fingerprint());
	GN_CHECK_EQ(code(concordia.call(request)), number(wire::ErrorCode::unauthenticated));
	request = f.request(concordia, SEARCH, query);
	request.subject_auth = "someone";
	GN_CHECK_EQ(code(concordia.call(request)), number(wire::ErrorCode::unauthenticated));
	request = f.request(concordia, SEARCH, query);
	request.contract_version = 2;
	GN_CHECK_EQ(code(concordia.call(request)), number(wire::ErrorCode::version_unsupported));

	for (const Json& wrong : { Json::object(), Json::object({ { "text", "a" }, { "k", 101 } }), Json::object({ { "text", "a" }, { "extra", 1 } }),
			 Json::object({ { "text", "a" }, { "categories", Json::array({ "nope" }) } }) }) {
		const celeritas::Answer answer = concordia.call(f.request(concordia, SEARCH, wrong));
		GN_CHECK_EQ(code(answer), number(wire::ErrorCode::invalid_argument));
		GN_CHECK(!answer.refused->retryable);
	}
}

GN_TEST("登録に無い相手とはつながらず、登録から外すと、張ってある接続も切れる") {
	Fixture f;
	const test::Caller concordia = f.caller("concordia");
	const test::Caller stranger = f.caller("actio");
	f.cernere.allow("concordia", concordia.key.fingerprint());
	f.open();
	const Json query = Json::object({ { "text", "a" } });
	GN_CHECK(concordia.call_once_known(f.request(concordia, SEARCH, query)).body.has_value());
	const celeritas::Answer unknown = stranger.call(f.request(stranger, SEARCH, query));
	GN_CHECK(!unknown.body && !unknown.refused);

	f.cernere.revoke("concordia");
	const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(10);
	celeritas::Answer after = concordia.call(f.request(concordia, SEARCH, query));
	while (after.body && std::chrono::steady_clock::now() < until) after = concordia.call(f.request(concordia, SEARCH, query));
	GN_CHECK(!after.body);
}

GN_TEST("模型が答えないときと中の失敗を分け、中身を相手に見せない") {
	Fixture f;
	const test::Caller concordia = f.caller("concordia");
	f.cernere.allow("concordia", concordia.key.fingerprint());
	std::atomic<bool> model_is_down{ true };
	f.services.query.query_many = [&](const std::vector<query::QueryInput>&) -> std::vector<query::QueryResult> {
		if (model_is_down) throw embedding::EmbeddingError("Ollama request failed: secret detail");
		throw std::runtime_error("database is locked: secret detail");
	};
	f.open();
	const Json query = Json::object({ { "text", "a" } });
	const celeritas::Answer down = concordia.call_once_known(f.request(concordia, SEARCH, query));
	GN_CHECK_EQ(code(down), number(wire::ErrorCode::embedding_unavailable));
	GN_CHECK(down.refused->retryable);
	GN_CHECK(!down.refused->message.contains("secret"));
	model_is_down = false;
	const celeritas::Answer broken = concordia.call(f.request(concordia, SEARCH, query));
	GN_CHECK_EQ(code(broken), number(wire::ErrorCode::internal));
	GN_CHECK(!broken.refused->message.contains("secret"));
	GN_CHECK(f.log.all().contains("database is locked"));
}

GN_TEST("検索は 16 本まで同時に進み、超えた要求はすぐ断られ、件数の読み取りは止まらない") {
	Fixture f;
	const test::Caller concordia = f.caller("concordia");
	const test::Caller memoria = f.caller("memoria");
	f.cernere.allow("concordia", concordia.key.fingerprint());
	f.cernere.allow("memoria", memoria.key.fingerprint());
	std::mutex mutex;
	std::condition_variable wake;
	std::size_t running = 0;
	bool release = false;
	f.services.query.query_many = [&](const std::vector<query::QueryInput>& inputs) {
		std::unique_lock lock(mutex);
		++running;
		wake.notify_all();
		wake.wait(lock, [&] { return release; });
		return std::vector<query::QueryResult>(inputs.size());
	};
	f.open();
	const Json query = Json::object({ { "text", "a" } });
	std::atomic<int> answered{ 0 };
	std::vector<std::jthread> searches;
	for (std::size_t i = 0; i < wire::SEARCHES_AT_ONCE; ++i) {
		searches.emplace_back([&] { answered += concordia.call_once_known(f.request(concordia, SEARCH, query)).body.has_value() ? 1 : 0; });
	}
	{
		std::unique_lock lock(mutex);
		const bool full = wake.wait_for(lock, std::chrono::seconds(15), [&] { return running == wire::SEARCHES_AT_ONCE; });
		if (!full) release = true;
		wake.notify_all();
		GN_CHECK(full);
	}
	const celeritas::Answer over = concordia.call(f.request(concordia, SEARCH, query));
	const celeritas::Answer stats = memoria.call_once_known(f.request(memoria, STATS, Json::object()));
	{
		const std::scoped_lock lock(mutex);
		release = true;
		wake.notify_all();
	}
	searches.clear();
	GN_CHECK_EQ(code(over), number(wire::ErrorCode::busy));
	GN_CHECK(over.refused->retryable);
	GN_CHECK(stats.body.has_value());
	GN_CHECK_EQ(answered.load(), static_cast<int>(wire::SEARCHES_AT_ONCE));
}

GN_TEST("1 フレームに収まらない答えも、欠けずに届く") {
	Fixture f;
	const test::Caller concordia = f.caller("concordia");
	f.cernere.allow("concordia", concordia.key.fingerprint());
	const std::string judgment(400'000, 'j');
	const auto small = f.services.query.query_many;
	f.services.query.query_many = [&](const std::vector<query::QueryInput>& inputs) {
		std::vector<query::QueryResult> out = small(inputs);
		out.at(0).cards.at(0).judgment = judgment;
		return out;
	};
	f.open();
	const celeritas::Answer found = concordia.call_once_known(f.request(concordia, SEARCH, Json::object({ { "text", "a" } })));
	GN_CHECK(found.body.has_value());
	GN_CHECK(found.body->at("cards").items().at(0).at("judgment").as_string() == judgment);
}

GN_TEST("止めるとき、受けていた要求には答え終えてから接続を閉じる") {
	Fixture f;
	const test::Caller concordia = f.caller("concordia");
	f.cernere.allow("concordia", concordia.key.fingerprint());
	std::promise<void> started;
	f.services.query.query_many = [&](const std::vector<query::QueryInput>& inputs) {
		started.set_value();
		std::this_thread::sleep_for(std::chrono::milliseconds(300));
		return std::vector<query::QueryResult>(inputs.size());
	};
	f.open();
	std::future<celeritas::Answer> answer =
		std::async(std::launch::async, [&] { return concordia.call_once_known(f.request(concordia, SEARCH, Json::object({ { "text", "a" } }))); });
	started.get_future().wait();
	f.link->stop();
	GN_CHECK(answer.get().body.has_value());
}

GN_TEST("鍵として読めない値では始まらず、値を文面に出さない") {
	Log log;
	wire::ServiceLinkOptions options{ .config = { .private_key_pem = "not a key", .cernere_keys = { std::string(64, 'a') }, .cernere_url = "", .client_id = "a", .client_secret = "b" },
		.operations = {}, .log = log.sink(), .local_name = test::unique_name("genius") };
	try {
		const wire::ServiceLink link(std::move(options));
	} catch (const std::runtime_error& error) {
		GN_CHECK(std::string(error.what()).contains("GENIUS_SERVICE_LINK_KEY"));
		GN_CHECK(!std::string(error.what()).contains("not a key"));
		return;
	}
	GN_CHECK(false);
}

GN_TEST_MAIN()
