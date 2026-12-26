// Domain: ingest-pipeline
#pragma once
//IngestService のテストの偽物 (test/ingest/*.test.ts の MemoryLogger・MemoryNotifier・fixture のリーダの移植)
//  run は別スレッドで走るので、記録する偽物はどれも mutex で守る
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <functional>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include "ingest/ingest_ports.hpp"

namespace gn::test {

class Gate {
public:
	void wait() {
		std::unique_lock lock(mutex_);
		opened_.wait(lock, [&] { return open_; });
	}
	void open() {
		{
			const std::lock_guard lock(mutex_);
			open_ = true;
		}
		opened_.notify_all();
	}

private:
	std::mutex mutex_;
	std::condition_variable opened_;
	bool open_ = false;
};

//スコープを出るときに Gate を開ける (検査が失敗して途中で抜けても、待たせた呼び出しを返してから後始末する)。
//待たせる側 (リーダ・service) より後に宣言する
class OpenOnExit {
public:
	explicit OpenOnExit(Gate& gate) : gate_(gate) {}
	~OpenOnExit() { gate_.open(); }
	OpenOnExit(const OpenOnExit&) = delete;
	OpenOnExit& operator=(const OpenOnExit&) = delete;

private:
	Gate& gate_;
};

//条件が立つまで待つ (vi.waitFor)。立たなければ std::runtime_error
inline void wait_until(const std::function<bool()>& condition, std::chrono::milliseconds limit = std::chrono::seconds(10)) {
	const auto deadline = std::chrono::steady_clock::now() + limit;
	while (!condition()) {
		if (std::chrono::steady_clock::now() > deadline) throw std::runtime_error("condition did not become true in time");
		std::this_thread::sleep_for(std::chrono::milliseconds(5));
	}
}

class MemoryLogger final : public ingest::IngestLogger {
public:
	std::function<void(const ingest::IngestLogEntry&)> before_append;	//投げれば append が投げる

	void append(const ingest::IngestLogEntry& entry) override {
		if (before_append) before_append(entry);
		const std::lock_guard lock(mutex_);
		entries_.push_back(entry);
	}
	std::vector<ingest::IngestLogEntry> entries() {
		const std::lock_guard lock(mutex_);
		return entries_;
	}
	std::optional<ingest::IngestLogEntry> find(const std::string& event) {
		const std::lock_guard lock(mutex_);
		for (const auto& entry : entries_) {
			if (entry.event == event) return entry;
		}
		return std::nullopt;
	}
	//JSON.stringify(logger.entries) の代わり: 全部の行をつなげた文字列
	std::string joined_lines() {
		const std::lock_guard lock(mutex_);
		std::string all;
		for (const auto& entry : entries_) all += ingest::ingest_log_line(entry);
		return all;
	}

private:
	std::mutex mutex_;
	std::vector<ingest::IngestLogEntry> entries_;
};

class MemoryNotifier final : public ingest::IngestRunNotifier {
public:
	std::optional<std::string> fail_with;

	void notify_run_outcome(const ingest::IngestRunNotification& notification) override {
		const std::lock_guard lock(mutex_);
		if (fail_with) throw std::runtime_error(*fail_with);
		notifications_.push_back(notification);
	}
	std::vector<ingest::IngestRunNotification> notifications() {
		const std::lock_guard lock(mutex_);
		return notifications_;
	}

private:
	std::mutex mutex_;
	std::vector<ingest::IngestRunNotification> notifications_;
};

class Warnings {
public:
	log::WarningSink sink() {
		return [this](const std::string& message) {
			const std::lock_guard lock(mutex_);
			messages_.push_back(message);
		};
	}
	std::vector<std::string> messages() {
		const std::lock_guard lock(mutex_);
		return messages_;
	}
	std::string joined() {
		std::string all;
		for (const auto& message : messages()) all += message + " ";
		return all;
	}
	bool any_contains(const std::string& needle) {
		for (const auto& message : messages()) {
			if (message.find(needle) != std::string::npos) return true;
		}
		return false;
	}

private:
	std::mutex mutex_;
	std::vector<std::string> messages_;
};

class FunctionDistiller final : public ingest::DocumentDistiller {
public:
	explicit FunctionDistiller(std::function<distill::DistillationResult(const readers::SourceDocument&)> body) : body_(std::move(body)) {}
	distill::DistillationResult distill(const readers::SourceDocument& document) override { return body_(document); }

private:
	std::function<distill::DistillationResult(const readers::SourceDocument&)> body_;
};

class FunctionResolver final : public ingest::ReaderResolver {
public:
	explicit FunctionResolver(std::function<readers::SourceReader*(const std::string&)> body) : body_(std::move(body)) {}
	readers::SourceReader* resolve(const std::string& source) override { return body_(source); }

private:
	std::function<readers::SourceReader*(const std::string&)> body_;
};

class FunctionHook final : public ingest::IngestCompletionHook {
public:
	explicit FunctionHook(std::function<ingest::IngestRunQuestions(std::string_view)> body) : body_(std::move(body)) {}
	ingest::IngestRunQuestions on_run_completed(std::string_view status, ingest::IngestRunFollower*) override { return body_(status); }

private:
	std::function<ingest::IngestRunQuestions(std::string_view)> body_;
};

inline readers::SourceDocumentDescriptor descriptor_of(const std::string& source, int tier, const std::string& locator, double mtime_ms) {
	readers::SourceDocumentDescriptor descriptor;
	descriptor.source = source;
	descriptor.tier = tier;
	descriptor.locator = locator;
	descriptor.mtime_ms = mtime_ms;
	return descriptor;
}

inline readers::SourceDocument document_of(const readers::SourceDocumentDescriptor& descriptor, std::string content) {
	return readers::SourceDocument{
		.descriptor = descriptor,
		.source_ref = descriptor.source + ":" + descriptor.locator,
		.title = descriptor.locator,
		.content = std::move(content),
		.metadata = json::Value::object(),
	};
}

inline readers::ReaderCursor cursor_at(double mtime_ms, const std::string& locator) {
	readers::ReaderCursor cursor;
	cursor.mtime_ms = mtime_ms;
	cursor.locator = locator;
	return cursor;
}

//関数で振る舞いを決めるリーダ。呼ばれた回数と読んだ descriptor を記録し、走っている呼び出しの数を数える
//(時間切れで置き去りにした呼び出しが戻るまで、テストがリーダを壊さないように)
class ScriptedReader final : public readers::SourceReader {
public:
	ScriptedReader(std::string source, int tier) : source_(std::move(source)), tier_(tier) {}
	~ScriptedReader() override { wait_until([this] { return in_flight_.load() == 0; }); }

	std::function<readers::SourceDocumentBatch(const std::optional<readers::ReaderCursor>&, const readers::ListDocumentsOptions&)> list;
	std::function<readers::SourceDocument(const readers::SourceDocumentDescriptor&)> read;

	const std::string& source() const override { return source_; }
	int tier() const override { return tier_; }
	readers::SourceDocumentBatch list_documents(const std::optional<readers::ReaderCursor>& cursor, const readers::ListDocumentsOptions& options) override {
		const InFlight guard(*this);
		{
			const std::lock_guard lock(mutex_);
			list_calls_ += 1;
			received_options_.push_back(options);
		}
		return list(cursor, options);
	}
	readers::SourceDocument read_document(const readers::SourceDocumentDescriptor& descriptor) override {
		const InFlight guard(*this);
		{
			const std::lock_guard lock(mutex_);
			read_descriptors_.push_back(descriptor);
		}
		return read(descriptor);
	}
	int list_calls() {
		const std::lock_guard lock(mutex_);
		return list_calls_;
	}
	std::vector<readers::ListDocumentsOptions> received_options() {
		const std::lock_guard lock(mutex_);
		return received_options_;
	}
	std::vector<std::string> read_locators() {
		const std::lock_guard lock(mutex_);
		std::vector<std::string> locators;
		for (const auto& descriptor : read_descriptors_) locators.push_back(descriptor.locator);
		return locators;
	}
	std::vector<std::optional<std::string>> read_native_ids() {
		const std::lock_guard lock(mutex_);
		std::vector<std::optional<std::string>> ids;
		for (const auto& descriptor : read_descriptors_) ids.push_back(descriptor.native_id);
		return ids;
	}

private:
	struct InFlight {
		explicit InFlight(ScriptedReader& reader) : reader_(reader) { reader_.in_flight_ += 1; }
		~InFlight() { reader_.in_flight_ -= 1; }
		ScriptedReader& reader_;
	};

	std::string source_;
	int tier_;
	std::mutex mutex_;
	int list_calls_ = 0;
	std::vector<readers::ListDocumentsOptions> received_options_;
	std::vector<readers::SourceDocumentDescriptor> read_descriptors_;
	std::atomic<int> in_flight_{ 0 };
};

}
