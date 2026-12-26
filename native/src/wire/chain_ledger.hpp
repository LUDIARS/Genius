// Domain: service-link
#pragma once
//ほかのサービスが始めたチェーンの記録を、再起動の後も残す (PostgreSQL の service_chains)
//  同じ DB を使う genius は 1 つだけ (待ち受けのポートを取った後に開く)
#include <vector>

#include <portus/chain_host.hpp>
#include <portus/db.hpp>

namespace gn::wire {

//Thread-safety: thread-safe。呼び出しごとに pool から接続を借りる。DB に届かなければ、どれも投げる
class ChainLedger {
public:
	explicit ChainLedger(portus::DbPool& pool) : pool_(pool) {}

	void save(const portus::ChainRecord& record);
	void forget(const portus::ChainKey& key);
	//読めない行は消す
	std::vector<portus::ChainRecord> load();

private:
	portus::DbPool& pool_;
};

}
