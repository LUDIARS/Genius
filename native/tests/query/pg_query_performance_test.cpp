// Domain: query-retrieval
//test/performance/query-performance.test.ts の移植 (PostgreSQL 版、W4b-4)。ケース名は TS の it('…') と同じ
//  本物の Ollama (bge-m3) が要るので、GENIUS_TEST_OLLAMA=1 のときだけ動かす (無ければ 77 = 「飛ばした」)
#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

#include "check.hpp"
#include "embedding/ollama_client.hpp"
#include "query/query_service.hpp"
#include "services/card_service_fixture.hpp"

using namespace gn;

namespace {

double now_ms() { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

query::QueryInput input(const std::string& text) {
	query::QueryInput in;
	in.text = text;
	in.domain = "work";
	in.k = 8;
	return in;
}

struct Fixture : test::PgMigratedSession {
	embedding::OllamaEmbeddingClient embedder{ { .base_url = "http://127.0.0.1:11434", .model = "bge-m3", .dimension = 1024, .fetch = {}, .timeout_ms = 120'000, .num_gpu = 0, .keep_alive = std::nullopt } };
	services::PgQueryVectorPort vectors{ *pool, 1024 };
	query::QueryService service{ { .embedder = embedder, .vectors = vectors } };

	Fixture() {
		cards::PgCardRepository cards(session);
		embedding::PgVectorStore store(session);
		session.transaction([&] {
			for (int i = 0; i < 1'000; ++i) {
				domain::CreateCardInput in;
				in.domain = i % 2 == 0 ? "work" : "hobby";
				in.visibility = i % 3 == 0 ? "sensitive" : "public";
				in.situation = "Synthetic situation " + std::to_string(i);
				in.judgment = "Synthetic judgment " + std::to_string(i);
				in.rationale = "Synthetic rationale " + std::to_string(i);
				in.tags = { "performance" };
				in.confidence = 0.8;
				in.source_ref = "fixture:performance-" + std::to_string(i);
				in.source_tier = i % 5 == 0 ? 2 : 1;
				store.insert(cards.create(in).id, test::unit_vector());
			}
		});
		embedder.assert_ready();
		(void)service.query(input("warm up local judgment retrieval"));
	}
};

}

GN_TEST("keeps p95 below 300ms including a real local bge-m3 embedding") {
	Fixture f;
	std::vector<double> durations;
	for (int sample = 0; sample < 20; ++sample) {
		const double started = now_ms();
		const auto result = f.service.query(input("choose a reversible implementation option sample " + std::to_string(sample)));
		durations.push_back(now_ms() - started);
		GN_CHECK(result.cards.size() <= 8);
	}
	std::ranges::sort(durations);
	const double p95 = durations.at(18);
	std::cout << "[query-performance] cards=1000 samples=20 p95=" << p95 << "ms\n";
	//既定の 300 ms は GPU のときの目標 (spec/feature/clone-db.md §6)。CPU の環境は GENIUS_PERF_P95_MS で実測に合わせる
	const char* budget = std::getenv("GENIUS_PERF_P95_MS");
	GN_CHECK(p95 < (budget != nullptr ? std::strtod(budget, nullptr) : 300.0));
}

GN_TEST("embeds a batch of queries faster per-query than embedding them one at a time") {
	Fixture f;
	std::vector<query::QueryInput> inputs;
	for (int i = 0; i < 8; ++i) inputs.push_back(input("sequential-vs-batched query embedding sample " + std::to_string(i)));
	const double sequential_started = now_ms();
	for (const auto& in : inputs) (void)f.service.query(in);
	const double sequential = now_ms() - sequential_started;
	const double batched_started = now_ms();
	const auto results = f.service.query_many(inputs);
	const double batched = now_ms() - batched_started;
	std::cout << "[query-batching] batchSize=8 sequential=" << sequential << "ms batched=" << batched << "ms\n";
	GN_CHECK_EQ(results.size(), std::size_t{ 8 });
	GN_CHECK(batched < sequential * 0.7);
}

int main(int argc, char** argv) {
	const char* enabled = std::getenv("GENIUS_TEST_OLLAMA");
	if (enabled == nullptr || std::string(enabled) != "1") {
		std::cout << "skip GENIUS_TEST_OLLAMA is not 1 (needs a local Ollama with bge-m3)\n";
		return 77;
	}
	return gn::test::run_all(argc, argv);
}
