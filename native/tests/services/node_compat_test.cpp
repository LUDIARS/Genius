// Domain: cards-store
//カードの service・検索・重複の検出・統計・書き出しの Node 版との突き合わせ (native/tests/tools/services-compat.ts が書いた手順と結果)
//  同じ手順を PostgreSQL の上で動かし、1 手ごとの結果か失敗の文面を比べる。意図した差は 2 つだけ:
//  - 入力の検証の文面 (Node 版は ZodError の一覧、C++ 版は最初の 1 つ。計画書 4.6 の W1c)
//  - 無いカテゴリ (Node 版はトリガーの文面、C++ 版は外部キーの SQLSTATE 23503。計画書 4.6 の PG-a)
//  検索の点は float32 の距離の足し方の差があるので 1e-6 で比べる
#include <string>

#include "check.hpp"
#include "domain/validation_error.hpp"
#include "json/stringify.hpp"
#include "pg/errors.hpp"
#include "services/compat_replay.hpp"

using namespace gn;
using namespace gn::test::compat;

GN_TEST("runs the same card, query, duplicate, stats and export steps as Node") {
	const Value expected = read_json("GN_SERVICES_COMPAT_JSON");
	Replay replay(*expected.find("embeddings"));
	const auto& steps = expected.find("steps")->as_array();
	GN_CHECK(steps.size() > 90);
	for (std::size_t i = 0; i < steps.size(); ++i) {
		const auto& step = steps[i];
		const std::string op = text_at(step, "op");
		const Value* node_error = step.find("outcome")->find("error");
		const std::string where = "step " + std::to_string(i + 1) + " " + op + " " + json::stringify(*step.find("args"));
		replay.step = static_cast<std::int64_t>(i + 1);
		try {
			const Value actual = replay.run(op, *step.find("args"));
			if (node_error != nullptr) throw test::Failure(where + ": Node failed with " + node_error->as_string());
			const Value& wanted = *step.find("outcome")->find("value");
			if (!same(actual, wanted, op == "query" ? 1e-6 : 0)) {
				throw test::Failure(where + "\n  actual " + json::stringify(actual) + "\n  node   " + json::stringify(wanted));
			}
		} catch (const test::Failure&) {
			throw;
		} catch (const std::exception& error) {
			if (node_error == nullptr) throw test::Failure(where + ": only the C++ build failed: " + error.what());
			const std::string& message = node_error->as_string();
			const bool same_failure = message.starts_with("[") ? dynamic_cast<const domain::ValidationError*>(&error) != nullptr
				: message == "clone_cards.category must exist in card_categories"
				? dynamic_cast<const pg::StatementRejected*>(&error) != nullptr && std::string(error.what()).find("23503") != std::string::npos
				: message == error.what();
			if (!same_failure) throw test::Failure(where + ": failed with \"" + error.what() + "\", Node with \"" + message + "\"");
		}
	}
}

GN_TEST_MAIN()
