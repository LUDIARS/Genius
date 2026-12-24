// Domain: distillation
#pragma once
//C-11 resolve_claude_model(configured_model, env): Claude の役割名は Concordia の対応モデル (環境変数
//LUDIARS_ONESHOT_MODEL_<ROLE>、無ければ役割の対応表) へ解決し、明示されたモデル ID はそのまま返す
//(src/contracts/claude-model.contract.ts の C++ 版)
#include <array>
#include <string>
#include <string_view>

#include <lapilli/one_shot.hpp>

#include "augur/contract_runtime.hpp"

namespace contracts {
namespace claude_model_detail {

//  /\[\d+[km]\]$/i で終わるか
inline bool has_context_suffix(std::string_view model) {
	if (model.size() < 4 || model.back() != ']') return false;
	const auto open = model.rfind('[');
	const char unit = model[model.size() - 2];
	if (open == std::string_view::npos || open + 3 > model.size() - 1 || (unit != 'k' && unit != 'm' && unit != 'K' && unit != 'M')) return false;
	for (std::size_t i = open + 1; i < model.size() - 2; ++i) {
		if (model[i] < '0' || model[i] > '9') return false;
	}
	return true;
}

inline std::string env_value(const lapilli::process::EnvList& env, const std::string& name) {
	for (const auto& [key, value] : env) if (key == name) return value;
	return {};
}

}

inline const auto resolve_claude_model_checks = augur::post_only(
	[](const std::string& result, const std::string& configured_model, const lapilli::process::EnvList& env) -> augur::Verdict {
		static constexpr std::array<std::string_view, 4> roles{ "opus", "sonnet", "haiku", "fable" };
		std::string_view role;
		for (const auto candidate : roles) {
			const bool suffixed = claude_model_detail::has_context_suffix(configured_model) && configured_model.starts_with(std::string(candidate) + "[");
			if (configured_model == candidate || suffixed) {
				role = candidate;
				break;
			}
		}
		if (role.empty()) return result == configured_model ? augur::pass() : augur::fail("explicit model ID changed");
		std::string upper(role);
		for (auto& c : upper) c = static_cast<char>(c - 'a' + 'A');
		std::string mapped = claude_model_detail::env_value(env, "LUDIARS_ONESHOT_MODEL_" + upper);
		if (mapped.empty()) mapped = lapilli::one_shot::role_map_model(env, lapilli::one_shot::Provider::claude, role).value_or(std::string(role));
		const std::string expected = mapped.find('[') != std::string::npos ? mapped : mapped + configured_model.substr(role.size());
		return result == expected ? augur::pass() : augur::fail("Claude role did not resolve to the configured mapping");
	});

}
