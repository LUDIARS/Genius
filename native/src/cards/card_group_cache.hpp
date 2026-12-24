// Domain: cards-store
#pragma once
//頻出カードグループのキャッシュ (src/cards/card-group-cache.ts の移植、spec/feature/operations.md §10)
//  1. 一度目は覚えない。hot_threshold 回引かれて初めて保存する
//  2. カードが変わったら全部捨てる (repository の書き込み版が変われば全 entry を捨てる)
//  3. 返すのは複製 (呼び出し側が並べ替えても保存物は壊れない)
//  参照回数の記録と保存物は、どちらも max_entries を上限に最も古く使われたものから捨てる (LRU)
//@implements SPEC-GENIUS-CARD-GROUP-CACHE
#include <cstdint>
#include <list>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include "domain/card.hpp"

namespace gn::cards {

struct CardGroupCacheOptions {
	std::int64_t hot_threshold = 2;	//この回数だけ引かれた条件を「頻出」とみなす (2 = 2 回目から覚える)
	std::int64_t max_entries = 64;
};

class CardGroupCache {
public:
	//hot_threshold / max_entries が 1 未満なら std::invalid_argument
	explicit CardGroupCache(const CardGroupCacheOptions& options = {});

	//参照を 1 回数え、保存済みで版が一致していればその複製を返す。miss のときだけ呼び出し側が DB を読む
	std::optional<std::vector<domain::CloneCard>> get(const std::string& key, const std::string& version);
	//頻出条件になっていれば保存する。まだなら何もしない
	void remember(const std::string& key, const std::string& version, const std::vector<domain::CloneCard>& cards);

private:
	//挿入順 = 使った順の LRU。list の末尾が最近
	template <class V>
	struct Lru {
		std::list<std::pair<std::string, V>> order;
		std::unordered_map<std::string, typename std::list<std::pair<std::string, V>>::iterator> index;

		V* find(const std::string& key);
		void put(const std::string& key, V value);	//末尾へ (既にあれば置き換えて末尾へ)
		void touch(const std::string& key);			//末尾へ送り直す
		void trim(std::size_t limit);				//古いものから捨てる
		void clear();
	};

	void use_version(const std::string& version);

	std::size_t hot_threshold_;
	std::size_t max_entries_;
	Lru<std::size_t> requests_;
	Lru<std::vector<domain::CloneCard>> entries_;
	std::optional<std::string> version_;
};

}
