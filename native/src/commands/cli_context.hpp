// Domain: cli-and-eval
#pragma once
//サブコマンドに渡す共通の文脈と、引数の読み方 (src/commands/command-context.ts・request-json.ts の移植)
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <portus/db.hpp>

#include "clock/now_ms.hpp"
#include "config/types.hpp"
#include "distill/distill_llm.hpp"
#include "json/value.hpp"
#include "net/fetch.hpp"

namespace gn::commands {

struct CliContext {
	const config::LoadedGeniusConfig& config;
	std::string base_url;	//Genius 自身の HTTP API
	net::Fetch fetch;
	std::function<void(const std::string& text)> write_stdout;
	std::function<std::unique_ptr<portus::DbPool>()> make_pool;	//DB を直接使うコマンドだけが呼ぶ
	std::function<std::unique_ptr<distill::DistillLlm>()> make_llm;
	clock::Clock clock{};

	//JSON.stringify(value, null, 2) と改行
	void print(const json::Value& value) const;
	//マイグレーションを当てた pool
	std::unique_ptr<portus::DbPool> open_database() const;
};

using QueryParameters = std::vector<std::pair<std::string, std::string>>;

//base_url + path に JSON を送り、JSON を受ける。2xx 以外と JSON でない応答は std::runtime_error (本文は文面に写さない)
json::Value request_json(const CliContext& context, const char* method, const std::string& path, const json::Value* body = nullptr,
	const QueryParameters& parameters = {});

//前後の空白を落とした値。無い・空なら "--<name> is required"
std::string required_option(const std::optional<std::string>& value, std::string_view name);
//"<name> must be a positive integer"。maximum があれば "<name> must be an integer from 1 through <maximum>"
std::int64_t positive_integer(const std::string& raw, const std::string& name, std::optional<std::int64_t> maximum = std::nullopt);
//決まった語のどれか。違えば "<name>: Invalid option: …"
std::string choice(const std::string& value, std::string_view name, std::span<const std::string_view> options);
//"a, b,,a" → ["a", "b"] (空を落とし、同じものは最初の 1 つ)。1 つも無ければ empty_message
std::vector<std::string> comma_list(const std::string& raw, const std::string& empty_message);

}
