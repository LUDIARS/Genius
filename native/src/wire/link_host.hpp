// Domain: service-link
//@spec サービス間の接続
#pragma once
//サービス間の接続の後ろにあるもの全部: チェーンの台帳、受ける操作、接続そのもの
#include <memory>
#include <string>

#include <celeritas/chain_service.hpp>
#include <portus/db.hpp>

#include "api/services.hpp"
#include "log/warning_sink.hpp"
#include "wire/chain_ledger.hpp"
#include "wire/end_watch.hpp"
#include "wire/ingest_chains.hpp"
#include "wire/link_config.hpp"
#include "wire/service_link.hpp"

namespace gn::wire {

//参照と口は LinkHost より長く生きること
struct LinkHostOptions {
	LinkConfig config;
	portus::DbPool& pool;
	const api::ApiServices& services;
	IngestSources ingest;
	log::WarningSink log;
	//ServiceLinkOptions と同じ。並べて動かす試験だけが替える
	std::string local_name{};
	std::string cernere_local_name{};
};

//Thread-safety: thread-safe
class LinkHost {
public:
	//開けなければ std::runtime_error (鍵の値は文面に入れない)
	explicit LinkHost(LinkHostOptions options);
	~LinkHost() { stop(); }
	LinkHost(const LinkHost&) = delete;
	LinkHost& operator=(const LinkHost&) = delete;

	const std::string& key_sha256() const { return link_->key_sha256(); }
	//受けるのをやめ、動いている取り込みを切りのよい所で終わらせ、チェーンの記録を残す。重ねて呼んでよい
	void stop();

private:
	std::unique_ptr<celeritas::ChainService> make_service();
	void take_back(const portus::ChainRecord& record);

	const log::WarningSink log_;
	ChainLedger ledger_;
	EndWatch ends_;
	IngestChains ingest_;
	std::unique_ptr<celeritas::ChainService> chains_;
	std::unique_ptr<ServiceLink> link_;
};

}
