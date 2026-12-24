// Domain: source-readers
#include "readers/tier_two_jsonl_reader.hpp"

#include <stdexcept>
#include <system_error>

#include "readers/batch.hpp"
#include "readers/file_stat.hpp"
#include "readers/file_tree.hpp"
#include "readers/reader_error.hpp"
#include "text/js_string.hpp"

namespace gn::readers {
namespace {

constexpr std::string_view EXTENSION = ".jsonl";

//path.basename(locator, ".jsonl") (拡張子は大小文字を区別する。名前が ".jsonl" だけなら、パスそのものが ".jsonl" のときだけ空)
std::string title_of(const std::string& locator) {
	const auto slash = locator.rfind('/');
	const std::string name = slash == std::string::npos ? locator : locator.substr(slash + 1);
	if (locator == EXTENSION) return "";
	if (name.size() > EXTENSION.size() && name.compare(name.size() - EXTENSION.size(), EXTENSION.size(), EXTENSION) == 0) {
		return name.substr(0, name.size() - EXTENSION.size());
	}
	return name;
}

}

TierTwoJsonlReader::TierTwoJsonlReader(std::string source, const std::string& root_directory, TranscriptRecordFormatter formatter,
	ConcordiaSessionProbe session_probe)
	: source_(std::move(source)), formatter_(std::move(formatter)), session_probe_(std::move(session_probe)) {
	if (text::js_trim(root_directory).empty()) throw std::invalid_argument("rootDirectory must be a non-empty path");
	root_directory_ = resolve_root(root_directory);
}

SourceDocumentBatch TierTwoJsonlReader::list_documents(const std::optional<ReaderCursor>& cursor, const ListDocumentsOptions& options) {
	const auto files = list_files_recursively(source_, root_directory_, [](const std::string& locator) { return lowercase_ends_with(locator, EXTENSION); });
	std::vector<SourceDocumentDescriptor> descriptors;
	for (const auto& file : files) {
		descriptors.push_back({ source_, tier(), file.locator, file.mtime_ms, file.size_bytes, std::nullopt });
	}
	return create_tier_two_batch(source_, std::move(descriptors), cursor, options.budget_files);
}

SourceDocument TierTwoJsonlReader::read_document(const SourceDocumentDescriptor& descriptor) {
	assert_descriptor(descriptor);
	const auto absolute_path = resolve_source_file(source_, root_directory_, descriptor.locator);
	std::error_code error;
	const auto stat = stat_path(absolute_path, error);
	if (!stat) throw SourceReaderError(source_, "JSONL source document is unavailable", { .locator = descriptor.locator, .cause = error });
	if (!stat->is_file) throw SourceReaderError(source_, "JSONL source document is not a file", { .locator = descriptor.locator });

	SourceDocument document{ descriptor, source_ref_for(descriptor), title_of(descriptor.locator),
		create_replayable_jsonl_transcript(source_, descriptor.locator, absolute_path, formatter_), json::Value::object() };
	document.metadata.set("format", "jsonl-transcript");
	const auto session_id = probe(absolute_path, descriptor.locator);
	document.metadata.set(std::string(CONCORDIA_SESSION_ID_METADATA_KEY), session_id ? json::Value(*session_id) : json::Value());
	return document;
}

std::optional<std::string> TierTwoJsonlReader::concordia_session_id_for(const std::string& locator) {
	if (!session_probe_) return std::nullopt;
	return probe(resolve_source_file(source_, root_directory_, locator), locator);
}

std::optional<std::string> TierTwoJsonlReader::probe(const std::string& absolute_path, const std::string& locator) {
	if (!session_probe_) return std::nullopt;
	try {
		return session_probe_(absolute_path);
	} catch (const std::system_error& error) {
		throw SourceReaderError(source_, "cannot probe the transcript's Concordia session", { .locator = locator, .cause = error.code() });
	} catch (const std::exception& error) {
		throw SourceReaderError(source_, "cannot probe the transcript's Concordia session", { .locator = locator, .cause_message = error.what() });
	}
}

void TierTwoJsonlReader::assert_descriptor(const SourceDocumentDescriptor& descriptor) const {
	if (descriptor.source != source_ || descriptor.tier != tier()) {
		throw SourceReaderError(source_, "descriptor belongs to another reader", { .locator = descriptor.locator });
	}
}

}
