// Domain: cli-and-eval
//CLI と HTTP クライアントの Node 版との突き合わせ (native/tests/tools/cli-compat.ts が書いた入力と結果)
//  同じ応答を返す fetch で動かし、送った要求 (URL・method・本文の綴り)・標準出力・終了コード・エラーの文面を比べる
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <sstream>

#include "check.hpp"
#include "client/base_url.hpp"
#include "client/contracts.hpp"
#include "client/genius_http_client.hpp"
#include "commands/cli.hpp"
#include "eval/gold_records.hpp"
#include "json/parse.hpp"
#include "json/stringify.hpp"
#include "temp_dir.hpp"

using namespace gn;
using json::Value;

namespace {

const Value& expectations() {
	static const Value value = [] {
		const char* path = std::getenv("GN_CLI_COMPAT_JSON");
		if (path == nullptr) throw test::Failure("GN_CLI_COMPAT_JSON is not set");
		std::ifstream file(path, std::ios::binary);
		if (!file) throw test::Failure(std::string("cannot open ") + path);
		std::ostringstream text;
		text << file.rdbuf();
		return json::parse(text.str());
	}();
	return value;
}

const Value::Array& cases(const char* key) { return expectations().find(key)->as_array(); }

net::Fetch fake_fetch(const Value& reply, Value::Array& calls) {
	return [&reply, &calls](const std::string& url, const portus::FetchRequest& request) {
		Value call = Value::object();
		call.set("url", url);
		call.set("method", request.method);
		call.set("body", request.body.empty() ? Value() : Value(request.body));
		calls.push_back(std::move(call));
		portus::FetchResponse response;
		response.status = static_cast<int>(reply.find("status")->as_number());
		response.body = reply.find("body")->as_string();
		return response;
	};
}

//違っていれば両方を出して数える
class Mismatches {
public:
	void compare(const std::string& what, const Value& node, const Value& cpp) {
		if (json::stringify(node) == json::stringify(cpp)) return;
		++count_;
		std::cerr << what.substr(0, 200) << "\n  node: " << json::stringify(node).substr(0, 600) << "\n  c++:  " << json::stringify(cpp).substr(0, 600) << "\n";
	}
	int count() const { return count_; }

private:
	int count_ = 0;
};

//{ reply, calls, result, error } の形の記録を、同じ応答で body を動かした結果と比べる
template <class Body>
void compare_client(const char* key, Body body) {
	Mismatches mismatches;
	for (const Value& item : cases(key)) {
		Value::Array calls;
		const client::GeniusHttpClient http({ .base_url = "http://127.0.0.1:4230", .fetch = fake_fetch(*item.find("reply"), calls) });
		Value result;
		Value error;
		try {
			result = json::stringify(body(http));
		} catch (const std::exception& failure) {
			error = std::string(failure.what());
		}
		const std::string what = std::string(key) + " " + json::stringify(*item.find("reply"));
		mismatches.compare(what, *item.find("calls"), Value(calls));
		mismatches.compare(what, *item.find("result"), result);
		mismatches.compare(what, *item.find("error"), error);
	}
	GN_CHECK_EQ(mismatches.count(), 0);
}

}

GN_TEST("コマンドの送る要求・出力・終了コード・文面が Node 版と同じ") {
	const test::TempDir directory;
	const std::string config_path = directory.file("genius.config.json");
	std::ofstream(config_path, std::ios::binary) << json::stringify(*expectations().find("config"));
	Mismatches mismatches;
	for (const Value& item : cases("cli")) {
		std::vector<std::string> argv;
		for (const Value& arg : item.find("argv")->as_array()) argv.push_back(arg.as_string());
		Value::Array calls;
		std::string out;
		Value code;
		bool failed = false;
		Value error;
		commands::CliDependencies dependencies;
		dependencies.config.config_path = config_path;
		dependencies.config.environment = config::fixed_environment({});
		dependencies.fetch = fake_fetch(*item.find("reply"), calls);
		dependencies.write_stdout = [&out](const std::string& text) { out += text; };
		dependencies.make_pool = []() -> std::unique_ptr<portus::DbPool> { throw test::Failure("must not open the database"); };
		try {
			code = commands::run_cli(argv, std::move(dependencies));
		} catch (const std::exception& failure) {
			failed = true;
			error = std::string(failure.what());
		}
		const std::string what = json::stringify(*item.find("argv")) + " <- " + json::stringify(*item.find("reply")).substr(0, 60);
		mismatches.compare(what, *item.find("calls"), Value(calls));
		mismatches.compare(what, *item.find("stdout"), out);
		mismatches.compare(what, *item.find("code"), code);
		mismatches.compare(what, *item.find("failed"), failed);
		//zod の例外は文面が違う (error は null)。C++ 版だけのサブコマンドの一覧が入る文面も飛ばす
		if (!item.find("error")->is_null() && !item.find("error")->as_string().starts_with("outcome requires one of")) mismatches.compare(what, *item.find("error"), error);
	}
	GN_CHECK(cases("cli").size() > 90);
	GN_CHECK_EQ(mismatches.count(), 0);
}

GN_TEST("接続先の決め方と文面が Node 版と同じ") {
	Mismatches mismatches;
	for (const Value& item : cases("baseUrls")) {
		std::map<std::string, std::string> environment;
		for (const json::Member& member : item.find("environment")->members()) environment.emplace(member.key, member.value.as_string());
		const Value& port = *item.find("port");
		Value url;
		Value error;
		try {
			url = client::resolve_genius_base_url(config::fixed_environment(environment), port.is_null() ? std::nullopt : std::optional(static_cast<int>(port.as_number())));
		} catch (const client::BaseUrlError& failure) {
			error = std::string(failure.what());
		}
		mismatches.compare(json::stringify(item), *item.find("url"), url);
		mismatches.compare(json::stringify(item), *item.find("error"), error);
	}
	GN_CHECK_EQ(mismatches.count(), 0);
}

GN_TEST("ingest の run の応答の読み方が Node 版と同じ") {
	compare_client("runs", [](const client::GeniusHttpClient& http) { return http.get_ingest_run("run/1"); });
}

GN_TEST("まとめての検索の応答の読み方が Node 版と同じ") {
	compare_client("batches", [](const client::GeniusHttpClient& http) {
		std::vector<Value> inputs;
		inputs.push_back(json::parse(R"({"text":" a ","k":8})"));
		inputs.push_back(json::parse(R"({"text":"b","domain":"work"})"));
		return Value(http.query_many(inputs));
	});
}

GN_TEST("外へ渡す検索の結果が Node 版と同じ") {
	compare_client("publicResults", [](const client::GeniusHttpClient& http) { return client::to_public_query_result(http.query(json::parse(R"({"text":"x"})"))); });
}

GN_TEST("正解データの読み方と文面が Node 版と同じ") {
	const test::TempDir directory;
	const std::string path = directory.file("gold.jsonl");
	Mismatches mismatches;
	for (const Value& item : cases("gold")) {
		std::ofstream(path, std::ios::binary) << item.find("contents")->as_string();
		Value records;
		Value error;
		try {
			Value::Array loaded;
			const auto gold = eval::load_gold_records(path);
			GN_CHECK(gold.has_value());
			for (const eval::GoldRecord& record : *gold) {
				Value::Array refs;
				for (const std::string& ref : record.expected_source_refs) refs.emplace_back(ref);
				Value out = Value::object();
				out.set("query", record.query);
				out.set("expectedSourceRefs", Value(std::move(refs)));
				loaded.push_back(std::move(out));
			}
			records = Value(std::move(loaded));
		} catch (const eval::GoldRecordError& failure) {
			error = std::string(failure.what());
		}
		mismatches.compare(json::stringify(*item.find("contents")), *item.find("records"), records);
		mismatches.compare(json::stringify(*item.find("contents")), *item.find("error"), error);
	}
	GN_CHECK_EQ(mismatches.count(), 0);
}

GN_TEST_MAIN()
