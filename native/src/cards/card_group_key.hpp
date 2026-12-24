// Domain: cards-store
#pragma once
//絞り込み条件をキャッシュのキーへ畳む (src/cards/card-group-key.ts の移植)
//  値の区切りは長さ接頭辞にして、"a|b" と "a" + "|b" のような取り違えを起こさない。キーの順に依らない
//  (値の無い項目は "" と同じ。TS の String(value) で文字列にしたものを渡す)
//@implements SPEC-GENIUS-CARD-GROUP-CACHE
#include <map>
#include <optional>
#include <string>

namespace gn::cards {

std::string card_group_key(const std::map<std::string, std::optional<std::string>>& parts);

}
