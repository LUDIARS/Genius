// Domain: service-link
//@spec ingest.run
#pragma once
//ほかのサービスが頼む取り込みを、チェーンで返す (spec/interface/ingest.md「ingest.run」)
//  取り込みそのものは HTTP の口と同じ IngestService が行う。ここは、その進みを作業の単位の木に写し、取消と期限を伝える
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <functional>
#include <map>
#include <memory>
#include <mutex>

#include <celeritas/chain_service.hpp>
#include <portus/chain_host.hpp>

#include "ingest/ingest_run_follower.hpp"
#include "ingest/ingest_types.hpp"
#include "log/warning_sink.hpp"

namespace gn::wire {

//別々の糸から呼ばれる。IngestChains より長く生きる
struct IngestSources {
	//IngestService::check と start
	std::function<void(const ingest::IngestOptions& options)> check;
	std::function<ingest::IngestRunRecord(const ingest::IngestOptions& options, ingest::IngestFollow follow)> start;
};

//Thread-safety: thread-safe
class IngestChains {
public:
	IngestChains(IngestSources sources, log::WarningSink log) : sources_(std::move(sources)), log_(std::move(log)) {}
	~IngestChains() { stop(); }
	IngestChains(const IngestChains&) = delete;
	IngestChains& operator=(const IngestChains&) = delete;

	static portus::ChainOperation declaration();
	celeritas::ChainEntrance entrance();
	//最初の要求の前に 1 度だけ
	void start(celeritas::ChainService::Advance advance) { advance_ = std::move(advance); }
	//このチェーンを取り消す。知らない key なら何もしない
	void cancel(const portus::ChainKey& key);
	//新しい文書を始めるのをやめさせ、新しい頼みを断る。待たない
	void wind_down() { stopping_ = true; }
	//wind_down をして、動いている取り込みが終わるのを待つ。重ねて呼んでよい
	void stop();

private:
	class Job;

	std::optional<celeritas::Refusal> check(const celeritas::Request& request);
	void begin(const portus::ChainKey& key, const celeritas::Request& request);
	void release(const portus::ChainKey& key);

	const IngestSources sources_;
	const log::WarningSink log_;
	celeritas::ChainService::Advance advance_;
	std::atomic<bool> stopping_{ false };
	std::mutex mutex_;
	std::condition_variable idle_;
	std::map<portus::ChainKey, std::shared_ptr<Job>> jobs_;
};

}
