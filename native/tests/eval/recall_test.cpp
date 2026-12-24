// Domain: cli-and-eval
//test/eval-recall.test.ts の recall@8 の移植 (W4b-4)。gold の読み込みと CLI のケースは W5
#include <string>
#include <utility>
#include <vector>

#include "check.hpp"
#include "eval/recall.hpp"

using namespace gn;

namespace {

eval::GoldRecord gold(std::string query, std::string expected) {
	eval::GoldRecord record;
	record.query = std::move(query);
	record.expected_source_refs.push_back(std::move(expected));
	return record;
}

}

GN_TEST("computes micro recall across expected source references using a single batched embed call") {
	int calls = 0;
	std::vector<query::QueryInput> received;
	//初期化子の並びで作ると GCC 15 の TSan ビルドが free-nonheap-object を誤検知するので、1 件ずつ入れる
	std::vector<eval::GoldRecord> records;
	records.push_back(gold("first", "a"));
	records.push_back(gold("second", "b"));
	records.back().expected_source_refs.emplace_back("c");
	const auto result = eval::evaluate_recall_at_k(records, [&](std::span<const query::QueryInput> inputs) {
		++calls;
		received.assign(inputs.begin(), inputs.end());
		std::vector<std::vector<std::string>> refs(2);
		refs[0].emplace_back("a");
		refs[1].emplace_back("b");
		refs[1].emplace_back("noise");
		return refs;
	}, 8);

	const eval::RecallEvaluation expected{ .k = 8, .queries = 2, .expected = 3, .hits = 2, .recall = 2.0 / 3.0 };
	GN_CHECK(result == expected);
	GN_CHECK_EQ(calls, 1);
	GN_CHECK(received.size() == 2 && received[0].text == "first" && received[1].text == "second");
	GN_CHECK(received[0].k == 8 && received[1].k == 8);
}

//--- C++ 版で足したケース ------------------------------------------------------------------------------

GN_TEST("refuses a non-positive k, an empty gold set and a short answer") {
	const auto nothing = [](std::span<const query::QueryInput>) { return std::vector<std::vector<std::string>>{}; };
	std::vector<eval::GoldRecord> records;
	records.push_back(gold("first", "a"));
	GN_CHECK_THROWS_WITH(eval::evaluate_recall_at_k(records, nothing, 0), std::invalid_argument, "Recall k must be a positive integer");
	GN_CHECK_THROWS_WITH(eval::evaluate_recall_at_k({}, nothing), std::invalid_argument, "requires at least one gold record");
	GN_CHECK_THROWS_WITH(eval::evaluate_recall_at_k(records, nothing), std::runtime_error, "Batched query returned 0 results for 1 records");
}

GN_TEST_MAIN()
