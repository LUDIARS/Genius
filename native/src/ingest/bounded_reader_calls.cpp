// Domain: ingest-pipeline
#include "ingest/bounded_reader_calls.hpp"

namespace gn::ingest {

std::shared_ptr<std::atomic<bool>> BoundedReaderCalls::acquire(const std::string& source, std::string_view operation) {
	const std::lock_guard lock(mutex_);
	auto& busy = busy_[source];
	if (!busy) busy = std::make_shared<std::atomic<bool>>(false);
	bool expected = false;
	if (!busy->compare_exchange_strong(expected, true)) {
		throw readers::SourceReaderError(source, std::string(operation) + " skipped: an earlier reader call that timed out has not returned yet");
	}
	return busy;
}

}
