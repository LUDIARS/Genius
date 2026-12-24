// Domain: distillation
#include "distill/claude_model.hpp"

#include <lapilli/one_shot.hpp>
#include "augur/contract_runtime.hpp" /* augur-inject:import:4aee69a6 */
#include "../contracts/claude_model.contract.hpp" /* augur-inject:contract-predicate:6db3d736 */

namespace gn::distill {
namespace {

//  /\[\d+[km]\]$/i の長さ (無ければ 0)
std::size_t context_suffix_length(const std::string& model) {
	if (!model.ends_with(']')) return 0;
	const auto open = model.rfind('[');
	if (open == std::string::npos || model.size() - open < 4) return 0;
	const char unit = model[model.size() - 2];
	if (unit != 'k' && unit != 'm' && unit != 'K' && unit != 'M') return 0;
	for (std::size_t i = open + 1; i < model.size() - 2; ++i) {
		if (model[i] < '0' || model[i] > '9') return 0;
	}
	return model.size() - open;
}

}

std::string resolve_claude_model(const std::string& configured_model, const lapilli::process::EnvList& env) { return ::augur::invoke_observed(::augur::ContractSpec{"C-11", "110a9204", "src/distill/claude_model.cpp:24"}, contracts::resolve_claude_model_checks, [&]() -> std::string { /* augur-inject:contract-wrap:110a9204 */
	const std::string role = configured_model.substr(0, configured_model.size() - context_suffix_length(configured_model));
	const auto provider = lapilli::one_shot::role_provider(role);
	if (provider != lapilli::one_shot::Provider::claude) return configured_model;
	return lapilli::one_shot::resolve_model(configured_model, lapilli::one_shot::Provider::claude, env);
}, configured_model, env); /* augur-inject:contract-end:110a9204 */ }

}
