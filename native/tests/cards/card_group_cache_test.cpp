// Domain: cards-store
//test/card-group-cache.test.ts の移植 (ケース名は TS の it('…') と同じ)
#include <algorithm>
#include <string>
#include <vector>

#include "cards/card_group_cache.hpp"
#include "cards/card_group_key.hpp"
#include "check.hpp"

using gn::cards::card_group_key;
using gn::cards::CardGroupCache;
using gn::domain::CloneCard;

namespace {

CloneCard card(const std::string& id) {
	CloneCard c;
	c.id = id;
	c.domain = "work";
	c.visibility = "public";
	c.situation = id + " situation";
	c.judgment = id + " judgment";
	c.rationale = id + " rationale";
	c.confidence = 0.9;
	c.source_ref = "memory:" + id + ".md#x";
	c.created_at = 1;
	c.updated_at = 1;
	return c;
}

std::vector<std::string> ids(const std::optional<std::vector<CloneCard>>& cards) {
	std::vector<std::string> out;
	if (cards) for (const auto& c : *cards) out.push_back(c.id);
	return out;
}

}

GN_TEST("does not collide when a value boundary shifts between fields") {
	//長さ接頭辞が無いと "a|b" と "a"+"|b" のような組が同じキーへ潰れる
	GN_CHECK(card_group_key({ { "category", "a|b" }, { "tag", std::nullopt } }) != card_group_key({ { "category", "a" }, { "tag", "b" } }));
}

GN_TEST("is independent of key order") {
	//std::map は挿入順に依らず並ぶ。TS の Object.keys(...).sort() と同じ綴りになることも見る
	GN_CHECK_EQ(card_group_key({ { "b", "2" }, { "a", "1" } }), std::string("a:1:1|b:1:2"));
}

GN_TEST("does not store a group that was only asked for once") {
	CardGroupCache cache({ .hot_threshold = 2 });
	GN_CHECK(!cache.get("k", "0:1").has_value());
	cache.remember("k", "0:1", { card("one") });
	GN_CHECK(!cache.get("k", "0:1").has_value());
}

GN_TEST("serves a group once it becomes hot") {
	CardGroupCache cache({ .hot_threshold = 2 });
	cache.get("k", "0:1");
	cache.remember("k", "0:1", { card("one") });
	GN_CHECK(!cache.get("k", "0:1").has_value());	//2 回目の参照でようやく「頻出」になる
	cache.remember("k", "0:1", { card("one") });
	GN_CHECK(ids(cache.get("k", "0:1")) == std::vector<std::string>{ "one" });
}

GN_TEST("misses after the card table is written to") {
	CardGroupCache cache({ .hot_threshold = 1 });
	cache.get("k", "7:1");
	cache.remember("k", "7:1", { card("one") });
	//版が進む = カードが書き換わった。古い並びを返してはいけない
	GN_CHECK(!cache.get("k", "8:1").has_value());
}

GN_TEST("hands out copies so a caller cannot mutate the stored group") {
	CardGroupCache cache({ .hot_threshold = 1 });
	cache.get("k", "0:1");
	cache.remember("k", "0:1", { card("one"), card("two") });
	auto first = *cache.get("k", "0:1");
	std::reverse(first.begin(), first.end());
	GN_CHECK((ids(cache.get("k", "0:1")) == std::vector<std::string>{ "one", "two" }));
}

GN_TEST("drops the least recently used group when full") {
	CardGroupCache cache({ .hot_threshold = 1, .max_entries = 2 });
	for (const char* key : { "a", "b" }) {
		cache.get(key, "0:1");
		cache.remember(key, "0:1", { card(key) });
	}
	cache.get("a", "0:1");	//a を最近使用にする
	cache.get("c", "0:1");
	cache.remember("c", "0:1", { card("c") });
	GN_CHECK(cache.get("a", "0:1").has_value());
	GN_CHECK(!cache.get("b", "0:1").has_value());
	GN_CHECK(cache.get("c", "0:1").has_value());
}

GN_TEST("bounds one-off request counters with the configured LRU limit") {
	CardGroupCache cache({ .hot_threshold = 2, .max_entries = 2 });
	for (const char* key : { "a", "b", "c" }) {
		cache.get(key, "0:1");
		cache.remember(key, "0:1", { card(key) });
	}
	//a の最初の参照は LRU 上限で忘れているので、再訪 1 回では保存しない
	cache.get("a", "0:1");
	cache.remember("a", "0:1", { card("a") });
	GN_CHECK(!cache.get("a", "0:1").has_value());
}

GN_TEST("rejects thresholds that would disable the hot check") {
	GN_CHECK_THROWS_WITH(CardGroupCache({ .hot_threshold = 0 }), std::invalid_argument, "hotThreshold");
	GN_CHECK_THROWS_WITH(CardGroupCache({ .max_entries = 0 }), std::invalid_argument, "maxEntries");
}

//--- C++ 版で足したケース ---

GN_TEST("counts key lengths in UTF-16 units like the Node build") {
	//"設計" は UTF-16 で 2 単位、"😀" は 2 単位
	GN_CHECK_EQ(card_group_key({ { "category", "設計" }, { "tag", "😀" } }), std::string("category:2:設計|tag:2:😀"));
}

GN_TEST_MAIN()
