// Domain: source-readers
//@spec 4. データソースと Tier
#include "readers/registry.hpp"

#include <stdexcept>

#include "readers/channel_archive_reader.hpp"
#include "readers/claude_jsonl_reader.hpp"
#include "readers/codex_jsonl_reader.hpp"
#include "readers/memory_reader.hpp"
#include "readers/reader_error.hpp"
#include "readers/review_reader.hpp"
#include "readers/session_log_reader.hpp"
#include "text/js_string.hpp"

namespace gn::readers {
namespace {

const std::optional<std::string>& configured_input(std::string_view source, const ReaderFactoryInputs& inputs) {
	if (source == "memory") return inputs.memory_dir;
	if (source == "session-logs") return inputs.session_logs_dir;
	if (source == "channel-archives") return inputs.channel_archives_dir;
	if (source == "review") return inputs.review_dir;
	if (source == "memoria") return inputs.memoria_base_url;
	if (source == "claude-jsonl") return inputs.claude_projects_dir;
	if (source == "codex-jsonl") return inputs.codex_sessions_dir;
	throw std::invalid_argument("unknown source: " + std::string(source));
}

const std::string& require_input(std::string_view source, const std::optional<std::string>& value) {
	if (!value || text::js_trim(*value).empty()) {
		throw SourceReaderError(std::string(source), "source is not configured");
	}
	return *value;
}

}

void ReaderRegistry::add(std::string source, std::unique_ptr<SourceReader> reader) {
	for (auto& entry : entries_) {
		if (entry.first == source) {
			entry.second = std::move(reader);
			return;
		}
	}
	entries_.emplace_back(std::move(source), std::move(reader));
}

SourceReader* ReaderRegistry::find(std::string_view source) const {
	for (const auto& entry : entries_) {
		if (entry.first == source) return entry.second.get();
	}
	return nullptr;
}

ReaderRegistry create_reader_registry(const ReaderFactoryInputs& inputs) {
	ReaderRegistry registry;
	for (const auto source : SOURCE_NAMES) {
		if (!configured_input(source, inputs)) continue;
		registry.add(std::string(source), create_source_reader(source, inputs));
	}
	return registry;
}

std::unique_ptr<SourceReader> create_source_reader(std::string_view source, const ReaderFactoryInputs& inputs) {
	const std::string& value = require_input(source, configured_input(source, inputs));
	if (source == "memory") return std::make_unique<MemoryReader>(value);
	if (source == "session-logs") return std::make_unique<SessionLogReader>(value);
	if (source == "channel-archives") return std::make_unique<ChannelArchiveReader>(value);
	if (source == "review") return std::make_unique<ReviewReader>(value);
	if (source == "memoria") return std::make_unique<MemoriaReader>(value, inputs.fetch);
	if (source == "claude-jsonl") return std::make_unique<ClaudeJsonlReader>(value);
	return std::make_unique<CodexJsonlReader>(value);	//configured_input が知らない source を先に弾いている
}

SourceReader& require_registered_reader(const ReaderRegistry& registry, std::string_view source) {
	SourceReader* reader = registry.find(source);
	if (reader == nullptr) throw SourceReaderError(std::string(source), "source is not configured");
	return *reader;
}

}
