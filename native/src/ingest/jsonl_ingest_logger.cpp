// Domain: ingest-pipeline
#include "ingest/jsonl_ingest_logger.hpp"

#include <cerrno>
#include <condition_variable>
#include <deque>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <stdexcept>
#include <system_error>
#include <thread>
#include <utility>

#include "log/exception_type_name.hpp"

namespace gn::ingest {
namespace {

enum class State { queued, writing, written, failed, dropped };

struct Item {
	std::string line;
	std::string event;
	State state = State::queued;
	bool abandoned = false;	//append が待つのをやめた
	std::string error_name;
};

void default_write_line(const std::string& path, const std::string& line) {
	const std::filesystem::path file(path);
	if (file.has_parent_path()) std::filesystem::create_directories(file.parent_path());
	std::ofstream out(file, std::ios::binary | std::ios::app);
	if (!out) throw std::system_error(errno, std::generic_category(), "cannot open ingest log");
	out.write(line.data(), static_cast<std::streamsize>(line.size()));
	out.flush();
	if (!out) throw std::system_error(errno, std::generic_category(), "cannot append to ingest log");
}

}

struct JsonlIngestLogger::Shared {
	std::string path;
	std::chrono::milliseconds append_timeout;
	log::WarningSink warn;
	IngestLogWrite write_line;
	std::mutex mutex;
	std::condition_variable changed;
	std::deque<std::shared_ptr<Item>> queue;
	std::uint64_t generation = 0;	//今の書き込みのスレッドの番号。違う番号のスレッドは手元の行を終えたら抜ける
	bool stopping = false;
};

namespace {

void writer_loop(const std::shared_ptr<JsonlIngestLogger::Shared>& shared, std::uint64_t generation) {
	std::unique_lock lock(shared->mutex);
	while (true) {
		shared->changed.wait(lock, [&] { return shared->stopping || shared->generation != generation || !shared->queue.empty(); });
		if (shared->generation != generation || shared->queue.empty()) return;
		const auto item = shared->queue.front();
		shared->queue.pop_front();
		if (item->state == State::dropped) continue;
		item->state = State::writing;
		lock.unlock();
		std::string error_name;
		try {
			shared->write_line(shared->path, item->line);
		} catch (...) {
			error_name = log::exception_type_name(std::current_exception());
		}
		lock.lock();
		item->state = error_name.empty() ? State::written : State::failed;
		item->error_name = error_name;
		shared->changed.notify_all();
		//置き去りにされた後の失敗だけはここで出す (待っている append はもういない)。logger を壊した後は出さない
		if (item->abandoned && !error_name.empty() && !shared->stopping) {
			shared->warn("Ingest log append failed after timeout (" + item->event + "): " + error_name);
		}
	}
}

void start_writer(const std::shared_ptr<JsonlIngestLogger::Shared>& shared, std::uint64_t generation) {
	std::thread([shared, generation] { writer_loop(shared, generation); }).detach();
}

}

JsonlIngestLogger::JsonlIngestLogger(std::string path, JsonlIngestLoggerOptions options) : shared_(std::make_shared<Shared>()) {
	if (options.append_timeout.count() <= 0) throw std::invalid_argument("ingest log append timeout must be positive");
	shared_->path = std::move(path);
	shared_->append_timeout = options.append_timeout;
	shared_->warn = options.warning_sink ? std::move(options.warning_sink) : log::stderr_warning_sink();
	shared_->write_line = options.write_line ? std::move(options.write_line) : IngestLogWrite(default_write_line);
	start_writer(shared_, shared_->generation);
}

JsonlIngestLogger::~JsonlIngestLogger() {
	const std::lock_guard lock(shared_->mutex);
	shared_->stopping = true;
	shared_->changed.notify_all();
}

void JsonlIngestLogger::append(const IngestLogEntry& entry) {
	auto item = std::make_shared<Item>();
	item->line = ingest_log_line(entry);
	item->event = entry.event;
	std::unique_lock lock(shared_->mutex);
	shared_->queue.push_back(item);
	shared_->changed.notify_all();
	const bool finished = shared_->changed.wait_for(lock, shared_->append_timeout,
		[&] { return item->state == State::written || item->state == State::failed; });
	if (!finished) {
		if (item->state == State::queued) {
			item->state = State::dropped;
		} else {
			//この行の書き込みが返らない。そのスレッドは置き去りにして、後ろの行のために新しいスレッドを立てる
			shared_->generation += 1;
			start_writer(shared_, shared_->generation);
		}
		item->abandoned = true;
		shared_->warn("Ingest log append timed out after " + std::to_string(shared_->append_timeout.count()) + "ms; dropped entry (" + item->event + ")");
		return;
	}
	if (item->state == State::failed) {
		shared_->warn("Ingest log append failed; dropped entry (" + item->event + "): " + item->error_name);
	}
}

}
