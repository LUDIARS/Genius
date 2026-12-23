//test/eval-recall.test.ts の recall@8 の移植 (W4b-4)。gold の読み込みと CLI のケースは W5
#include <string>
#include <vector>

#include "check.hpp"
#include "eval/recall.hpp"

using namespace gn;

GN_TEST("computes micro recall across expected source references using a single batched embed call") {
	int calls = 0;
	std::vector<query::QueryInput> received;
	const std::vector<eval::GoldRecord> records{ { "first", { "a" } }, { "second", { "b", "c" } } };
	const auto result = eval::evaluate_recall_at_k(records, [&](std::span<const query::QueryInput> inputs) {
		++calls;
		received.assign(inputs.begin(), inputs.end());
		return std::vector<std::vector<std::string>>{ { "a" }, { "b", "noise" } };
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
	const std::vector<eval::GoldRecord> records{ { "first", { "a" } } };
	GN_CHECK_THROWS_WITH(eval::evaluate_recall_at_k(records, nothing, 0), std::invalid_argument, "Recall k must be a positive integer");
	GN_CHECK_THROWS_WITH(eval::evaluate_recall_at_k({}, nothing), std::invalid_argument, "requires at least one gold record");
	GN_CHECK_THROWS_WITH(eval::evaluate_recall_at_k(records, nothing), std::runtime_error, "Batched query returned 0 results for 1 records");
}

GN_TEST_MAIN()
