// Domain: cards-store
#include "cards/card_group_cache.hpp"

#include <stdexcept>

namespace gn::cards {

template <class V>
V* CardGroupCache::Lru<V>::find(const std::string& key) {
	const auto it = index.find(key);
	return it == index.end() ? nullptr : &it->second->second;
}

template <class V>
void CardGroupCache::Lru<V>::put(const std::string& key, V value) {
	const auto it = index.find(key);
	if (it != index.end()) {
		order.erase(it->second);
		index.erase(it);
	}
	order.emplace_back(key, std::move(value));
	index[key] = std::prev(order.end());
}

template <class V>
void CardGroupCache::Lru<V>::touch(const std::string& key) {
	const auto it = index.find(key);
	if (it != index.end()) order.splice(order.end(), order, it->second);
}

template <class V>
void CardGroupCache::Lru<V>::trim(std::size_t limit) {
	while (order.size() > limit) {
		index.erase(order.front().first);
		order.pop_front();
	}
}

template <class V>
void CardGroupCache::Lru<V>::clear() {
	order.clear();
	index.clear();
}

CardGroupCache::CardGroupCache(const CardGroupCacheOptions& options) {
	if (options.hot_threshold < 1) throw std::invalid_argument("cardGroupCache.hotThreshold must be an integer >= 1");
	if (options.max_entries < 1) throw std::invalid_argument("cardGroupCache.maxEntries must be an integer >= 1");
	hot_threshold_ = static_cast<std::size_t>(options.hot_threshold);
	max_entries_ = static_cast<std::size_t>(options.max_entries);
}

std::optional<std::vector<domain::CloneCard>> CardGroupCache::get(const std::string& key, const std::string& version) {
	use_version(version);
	//参照回数側も LRU にする (検索語を含む一度きりの条件を持ち続けない)
	const std::size_t* seen = requests_.find(key);
	requests_.put(key, (seen == nullptr ? 0 : *seen) + 1);
	requests_.trim(max_entries_);
	const auto* entry = entries_.find(key);
	if (entry == nullptr) return std::nullopt;
	std::vector<domain::CloneCard> copy = *entry;
	entries_.touch(key);
	return copy;
}

void CardGroupCache::remember(const std::string& key, const std::string& version, const std::vector<domain::CloneCard>& cards) {
	use_version(version);
	const std::size_t* seen = requests_.find(key);
	if (seen == nullptr || *seen < hot_threshold_) return;
	entries_.put(key, cards);
	entries_.trim(max_entries_);
}

void CardGroupCache::use_version(const std::string& version) {
	//旧版のカード内容を、使われていないグループも含めて持ち続けない
	if (version_ && *version_ != version) entries_.clear();
	version_ = version;
}

}
