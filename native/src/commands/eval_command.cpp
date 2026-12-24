// Domain: cli-and-eval
#include "commands/eval_command.hpp"

#include <cstdio>
#include <filesystem>
#include <iostream>
#include <utility>

#include "client/genius_http_client.hpp"
#include "commands/parse_args.hpp"
#include "eval/gold_records.hpp"

namespace gn::commands {
namespace {

constexpr std::int64_t RECALL_K = 8;

std::filesystem::path to_path(const std::string& text) { return { std::u8string(text.begin(), text.end()) }; }

std::string to_utf8(const std::filesystem::path& path) {
	const std::u8string text = path.u8string();
	return { text.begin(), text.end() };
}

eval::RecallQuery query_through(const client::GeniusHttpClient& client) {
	return [&client](std::span<const query::QueryInput> inputs) {
		std::vector<json::Value> requests;
		for (const query::QueryInput& input : inputs) {
			json::Value request = json::Value::object();
			request.set("text", input.text);
			request.set("k", static_cast<double>(input.k));
			requests.push_back(std::move(request));
		}
		std::vector<std::vector<std::string>> refs;
		for (const json::Value& result : client.query_many(requests)) {
			std::vector<std::string> found;
			for (const json::Value& card : result.find("cards")->as_array()) found.push_back(card.find("sourceRef")->as_string());
			refs.push_back(std::move(found));
		}
		return refs;
	};
}

//Number#toFixed(4)。0〜1 の値だけに使う
std::string to_fixed4(double value) {
	char buffer[32];
	(void)std::snprintf(buffer, sizeof buffer, "%.4f", value);
	return buffer;
}

}

int run_eval_command(const std::vector<std::string>& args, EvalDependencies dependencies) {
	const ParsedArgs parsed = parse_args(args, { { "gold" } }, false);
	const auto write_stdout = dependencies.write_stdout ? std::move(dependencies.write_stdout) : [](const std::string& text) { std::cout << text << std::flush; };
	const std::filesystem::path cwd = dependencies.config.cwd ? to_path(*dependencies.config.cwd) : std::filesystem::current_path();
	const std::string gold_path = to_utf8((cwd / to_path(parsed.value("gold").value_or("eval/gold.jsonl"))).lexically_normal().make_preferred());
	const auto gold = eval::load_gold_records(gold_path);
	if (!gold) {
		write_stdout("ゴールド評価データは未作成です: " + gold_path + "\n");
		return 0;
	}
	std::optional<client::GeniusHttpClient> client;
	if (!dependencies.query) {
		client.emplace(client::create_genius_http_client(dependencies.config, std::move(dependencies.fetch)));
		dependencies.query = query_through(*client);
	}
	const eval::RecallEvaluation result = eval::evaluate_recall_at_k(*gold, dependencies.query, RECALL_K);
	write_stdout("recall@" + std::to_string(result.k) + ": " + to_fixed4(result.recall) + " (" + std::to_string(result.hits) + "/" + std::to_string(result.expected)
		+ ", queries=" + std::to_string(result.queries) + ")\n");
	return 0;
}

}
