// Domain: cards-store
#pragma once
//1 枚のカードの置き換えの履歴をたどる (src/cards/supersede-chain.ts の移植、spec/feature/operations.md §5)
//  superseded_by は前向きには 1 本の鎖だが、複数のカードが同じ置き換え先を指せるので、後ろ向きは幅優先でたどる。
//  どちらも訪問済みの集合を持つ (書き込み時に循環は拒むが、古い行の不整合で読みが止まらないように)
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "domain/card.hpp"

namespace gn::cards {

struct SupersedeChain {
	domain::CloneCard card;
	std::vector<domain::CloneCard> supersedes;		//このカードが置き換えたもの (推移的、古い順)
	std::vector<domain::CloneCard> superseded_by;	//このカードを置き換えたもの (superseded_by を前へ)
};

//repository の狭い口
struct SupersedeChainSource {
	std::function<std::optional<domain::CloneCard>(const std::string& id)> get_by_id;
	std::function<std::vector<domain::CloneCard>(const std::string& id)> list_superseded_by_card_id;
};

//カードが無ければ nullopt。置き換え先が見つからなければ std::runtime_error
std::optional<SupersedeChain> resolve_supersede_chain(const SupersedeChainSource& source, const std::string& id);

}
