// Domain: cli-and-eval
//test/eval-recall.test.ts の gold の読み込みと CLI のケースの移植 (W5b)。recall の計算は tests/eval/recall_test.cpp
#include <fstream>
#include <string>
#include <vector>

#include "check.hpp"
#include "commands/eval_command.hpp"
#include "eval/gold_records.hpp"
#include "temp_dir.hpp"

using namespace gn;

namespace {

void write(const std::string& path, const std::string& text) { std::ofstream(path, std::ios::binary) << text; }

std::vector<std::string> gold_option(const std::string& path) {
	std::vector<std::string> args;
	args.push_back("--gold=" + path);
	return args;
}

struct Run {
	std::string output;
	int queries = 0;

	commands::EvalDependencies dependencies(const test::TempDir& directory) {
		commands::EvalDependencies out;
		out.config.cwd = directory.path().string();
		out.config.environment = config::fixed_environment({ { "GENIUS_BASE_URL", "http://127.0.0.1:4230" } });
		out.write_stdout = [this](const std::string& text) { output += text; };
		out.query = [this](std::span<const query::QueryInput>) -> std::vector<std::vector<std::string>> {
			++queries;
			throw test::Failure("must not query");
		};
		return out;
	}
};

}

GN_TEST("loads the canonical query and expectedSourceRefs shape") {
	const test::TempDir directory;
	const std::string path = directory.file("gold.jsonl");
	write(path, "{\"query\":\"first\",\"expectedSourceRefs\":[\"memory:first\"]}\n{\"query\":\"second\",\"expectedSourceRefs\":[\"memory:second\",\"memory:other\"]}");
	const auto records = eval::load_gold_records(path);
	GN_CHECK(records.has_value());
	GN_CHECK_EQ(records->size(), std::size_t{ 2 });
	GN_CHECK_EQ(records->at(1).expected_source_refs.size(), std::size_t{ 2 });
	GN_CHECK(!eval::load_gold_records(directory.file("nothing.jsonl")).has_value());
	GN_CHECK_THROWS_WITH(eval::load_gold_records(directory.path().string()), eval::GoldRecordError, "Failed to read gold evaluation file");
}

GN_TEST("reports malformed lines with their line number") {
	const test::TempDir directory;
	const std::string path = directory.file("gold.jsonl");
	write(path, "{\"query\":\"ok\",\"expectedSourceRefs\":[\"ref\"]}\nnot-json\n");
	GN_CHECK_THROWS_WITH(eval::load_gold_records(path), eval::GoldRecordError, "line 2: invalid JSON");
}

GN_TEST("prints an explicit Japanese message and exits zero when gold is missing") {
	const test::TempDir directory;
	Run run;
	GN_CHECK_EQ(commands::run_eval_command({}, run.dependencies(directory)), 0);
	GN_CHECK_EQ(run.output, "ゴールド評価データは未作成です: " + (directory.path() / "eval" / "gold.jsonl").string() + "\n");
	GN_CHECK_EQ(run.queries, 0);
}

GN_TEST("fails before querying when an existing gold file is malformed") {
	const test::TempDir directory;
	const std::string path = directory.file("gold.jsonl");
	write(path, "{\"query\":\"missing expected refs\"}\n");
	Run run;
	GN_CHECK_THROWS_WITH(commands::run_eval_command(gold_option(path), run.dependencies(directory)), eval::GoldRecordError, "expectedSourceRefs");
	GN_CHECK_EQ(run.queries, 0);
}

//C++ 版で足したケース
GN_TEST("動いているサーバへ 1 回でまとめて送り、再現率を小数 4 桁で出す") {
	const test::TempDir directory;
	write(directory.file("gold.jsonl"), "{\"query\":\"a\",\"expectedSourceRefs\":[\"memory:a\",\"memory:x\"]}\n{\"query\":\"b\",\"expectedSourceRefs\":[\"memory:b\"]}\n");
	const auto card = [](const std::string& ref) {
		return R"({"id":"c","domain":"work","visibility":"public","category":null,"situation":"s","judgment":"j","rationale":"r","tags":[],"sourceRef":")" + ref
			+ R"(","sourceTier":1,"confidence":1,"supersededBy":null,"retiredAt":null,"createdAt":1,"updatedAt":1,"score":1})";
	};
	Run run;
	commands::EvalDependencies dependencies = run.dependencies(directory);
	dependencies.query = {};
	std::string sent;
	dependencies.fetch = [&](const std::string& url, const portus::FetchRequest& request) {
		sent += url + " " + request.body + "\n";
		portus::FetchResponse response;
		response.status = 200;
		response.body = R"({"results":[{"cards":[)" + card("memory:a") + R"(],"tookMs":1},{"cards":[)" + card("memory:b") + R"(],"tookMs":1}]})";
		return response;
	};
	GN_CHECK_EQ(commands::run_eval_command(gold_option("gold.jsonl"), std::move(dependencies)), 0);
	GN_CHECK_EQ(sent, std::string("http://127.0.0.1:4230/api/clone/query-batch {\"queries\":[{\"text\":\"a\",\"k\":8},{\"text\":\"b\",\"k\":8}]}\n"));
	GN_CHECK_EQ(run.output, std::string("recall@8: 0.6667 (2/3, queries=2)\n"));
}

GN_TEST_MAIN()
