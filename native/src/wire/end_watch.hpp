// Domain: service-link
#pragma once
//止まる前に、終わったチェーンの最後の姿が台帳に書かれるのを待つ
//  ChainService::stop は、まだ書いていない変化を捨てる。書かれないまま止まると、終わった仕事が、再起動の後に interrupted と読まれる
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <mutex>
#include <set>
#include <utility>

#include <celeritas/chain_service.hpp>
#include <portus/chain_host.hpp>

namespace gn::wire {

//Thread-safety: thread-safe
class EndWatch {
public:
	//チェーンを終わらせた advance を控える。返したものは、この部品より長く使わない
	celeritas::ChainService::Advance watching(celeritas::ChainService::Advance advance) {
		return [this, advance = std::move(advance)](const portus::ChainKey& key, const std::function<void(portus::ChainTree& tree, std::int64_t now_ms)>& act) {
			return advance(key, [&](portus::ChainTree& tree, std::int64_t now_ms) {
				const bool open = !tree.finished();
				act(tree, now_ms);
				if (!open || !tree.finished()) return;
				const std::lock_guard lock(mutex_);
				ending_.insert(key);
			});
		};
	}
	//台帳に書いた
	void saved(const portus::ChainRecord& record) {
		if (record.finished_at_ms) forgotten(record.key);
	}
	void forgotten(const portus::ChainKey& key) {
		const std::lock_guard lock(mutex_);
		ending_.erase(key);
		written_.notify_all();
	}
	//全部書けたか、limit が過ぎるまで待つ
	void wait(std::chrono::milliseconds limit) {
		std::unique_lock lock(mutex_);
		written_.wait_for(lock, limit, [this] { return ending_.empty(); });
	}

private:
	std::mutex mutex_;
	std::condition_variable written_;
	std::set<portus::ChainKey> ending_;
};

}
