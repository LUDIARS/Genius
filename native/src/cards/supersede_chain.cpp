// Domain: cards-store
#include "cards/supersede_chain.hpp"

#include <algorithm>
#include <deque>
#include <stdexcept>
#include <unordered_set>

namespace gn::cards {
namespace {

std::vector<domain::CloneCard> collect_replacements(const SupersedeChainSource& source, const domain::CloneCard& card) {
	std::vector<domain::CloneCard> replacements;
	std::unordered_set<std::string> visited{ card.id };
	std::optional<std::string> next = card.superseded_by;
	while (next && !visited.contains(*next)) {
		visited.insert(*next);
		auto replacement = source.get_by_id(*next);
		if (!replacement) throw std::runtime_error("Superseding card not found: " + *next);
		next = replacement->superseded_by;
		replacements.push_back(std::move(*replacement));
	}
	return replacements;
}

std::vector<domain::CloneCard> collect_superseded(const SupersedeChainSource& source, const domain::CloneCard& card) {
	std::vector<domain::CloneCard> superseded;
	std::unordered_set<std::string> visited{ card.id };
	std::deque<std::string> queue{ card.id };
	while (!queue.empty()) {
		const std::string current = queue.front();
		queue.pop_front();
		for (auto& predecessor : source.list_superseded_by_card_id(current)) {
			if (visited.contains(predecessor.id)) continue;
			visited.insert(predecessor.id);
			queue.push_back(predecessor.id);
			superseded.push_back(std::move(predecessor));
		}
	}
	//TS の Array.prototype.sort は安定。同じ時刻は見つけた順のまま
	std::stable_sort(superseded.begin(), superseded.end(),
		[](const domain::CloneCard& a, const domain::CloneCard& b) { return a.created_at < b.created_at; });
	return superseded;
}

}

std::optional<SupersedeChain> resolve_supersede_chain(const SupersedeChainSource& source, const std::string& id) {
	auto card = source.get_by_id(id);
	if (!card) return std::nullopt;
	SupersedeChain chain;
	chain.supersedes = collect_superseded(source, *card);
	chain.superseded_by = collect_replacements(source, *card);
	chain.card = std::move(*card);
	return chain;
}

}
