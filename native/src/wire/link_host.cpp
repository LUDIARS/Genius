// Domain: service-link
#include "wire/link_host.hpp"

#include <chrono>
#include <exception>
#include <span>
#include <utility>
#include <vector>

#include "wire/reads.hpp"

namespace gn::wire {
namespace {

constexpr std::chrono::seconds LAST_SAVE_LIMIT{ 5 };

}

LinkHost::LinkHost(LinkHostOptions options)
	: log_(options.log), ledger_(options.pool), ingest_(std::move(options.ingest), options.log), chains_(make_service()) {
	std::vector<celeritas::Operation> operations = chains_->operations({ ingest_.entrance() });
	for (const portus::ChainRecord& record : ledger_.load()) take_back(record);
	for (celeritas::Operation& read : read_operations(options.services, options.log)) operations.push_back(std::move(read));
	ingest_.start(ends_.watching(chains_->advancer()));
	link_ = std::make_unique<ServiceLink>(ServiceLinkOptions{ .config = std::move(options.config),
		.operations = std::move(operations),
		.workers = READ_WORKERS,
		.log = std::move(options.log),
		.local_name = std::move(options.local_name),
		.cernere_local_name = std::move(options.cernere_local_name) });
}

void LinkHost::take_back(const portus::ChainRecord& record) {
	//途中だった取り込みは、前のプロセスと一緒に終わっている (interrupted)。保存したカードは残っている
	const portus::ChainOperation declared = IngestChains::declaration();
	if (record.operation == declared.operation && chains_->restore(record, declared)) return;
	ledger_.forget(record.key);
}

std::unique_ptr<celeritas::ChainService> LinkHost::make_service() {
	celeritas::ChainServiceOptions options;
	options.stop = [this](const portus::ChainKey& key, std::span<const std::string>) { ingest_.cancel(key); };
	options.save = [this](const portus::ChainRecord& record) {
		try {
			ledger_.save(record);
			ends_.saved(record);
			return true;
		} catch (const std::exception& error) {
			log_("[service-link] a chain cannot be kept: " + std::string(error.what()));
			return false;
		}
	};
	options.forget = [this](const portus::ChainKey& key) {
		ends_.forgotten(key);
		try {
			ledger_.forget(key);
		} catch (const std::exception& error) {
			log_("[service-link] a chain cannot be deleted: " + std::string(error.what()));
		}
	};
	options.log = [this](const std::string& line) { log_("[service-link] " + line); };
	return std::make_unique<celeritas::ChainService>(std::move(options));
}

void LinkHost::stop() {
	if (link_) link_->stop();
	ingest_.stop();
	ends_.wait(LAST_SAVE_LIMIT);
	chains_->stop();
}

}
