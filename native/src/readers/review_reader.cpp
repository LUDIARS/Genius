// Domain: source-readers
#include "readers/review_reader.hpp"

#include <algorithm>
#include <stdexcept>

#include "json/parse.hpp"
#include "json/stringify.hpp"
#include "readers/batch.hpp"
#include "readers/file_stat.hpp"
#include "readers/markdown.hpp"
#include "readers/reader_error.hpp"
#include "readers/text_file.hpp"
#include "text/js_string.hpp"

namespace gn::readers {
namespace {

//root 直下か 1 段下の latest.json (名前の大小文字は問わない)
bool is_project_latest_manifest(const std::string& locator) {
	const auto parts = static_cast<std::size_t>(std::count(locator.begin(), locator.end(), '/')) + 1;
	const auto slash = locator.rfind('/');
	const std::string name = slash == std::string::npos ? locator : locator.substr(slash + 1);
	return name.size() == 11 && lowercase_ends_with(name, "latest.json") && parts <= 2;
}

//  /^\d{4}-\d{2}-\d{2}$/ (\d は ASCII の数字だけ)
bool is_iso_date(const std::string& value) {
	if (value.size() != 10) return false;
	for (std::size_t i = 0; i < value.size(); ++i) {
		const bool dash = i == 4 || i == 7;
		if (dash ? value[i] != '-' : (value[i] < '0' || value[i] > '9')) return false;
	}
	return true;
}

std::string directory_of(const std::string& locator) {
	const auto slash = locator.rfind('/');
	return slash == std::string::npos ? std::string() : locator.substr(0, slash);
}

}

ReviewReader::ReviewReader(const std::string& root_directory) {
	if (text::js_trim(root_directory).empty()) throw std::invalid_argument("rootDirectory must be a non-empty path");
	root_directory_ = resolve_root(root_directory);
}

SourceDocumentBatch ReviewReader::list_documents(const std::optional<ReaderCursor>& cursor, const ListDocumentsOptions&) {
	const auto manifests = list_files_recursively(source_, root_directory_, is_project_latest_manifest);
	std::vector<SourceDocumentDescriptor> descriptors;
	for (const auto& manifest : manifests) {
		const auto value = read_manifest(manifest.locator);
		const std::string project = directory_of(manifest.locator);
		const std::string project_directory = project.empty() ? root_directory_ : resolve_source_file(source_, root_directory_, project);
		const auto markdown_files = list_latest_markdown(join_path(project_directory, value.date));
		//日次差分レビュー (format_version 2) は review.json だけを書き、Markdown を残さない。エラーではなく
		//「新しいフル形式のレビューが無い」なので読み飛ばす (throw すると review ソース全体が毎 run 失敗する — Memoria #696)
		for (const auto& markdown : markdown_files) {
			const std::string prefix = project.empty() ? value.date : project + "/" + value.date;
			descriptors.push_back({ source_, tier(), prefix + "/" + markdown.locator, std::max(manifest.mtime_ms, markdown.mtime_ms),
				markdown.size_bytes, manifest.locator });
		}
	}
	return create_tier_one_batch(source_, std::move(descriptors), cursor);
}

SourceDocument ReviewReader::read_document(const SourceDocumentDescriptor& descriptor) {
	assert_descriptor(descriptor);
	if (!descriptor.native_id) {
		throw SourceReaderError(source_, "review descriptor has no manifest locator", { .locator = descriptor.locator });
	}
	const auto markdown_path = resolve_source_file(source_, root_directory_, descriptor.locator);
	auto manifest = read_manifest(*descriptor.native_id);
	std::error_code error;
	const auto markdown = read_text_file(markdown_path, error);
	if (!markdown) throw SourceReaderError(source_, "cannot read review Markdown", { .locator = descriptor.locator, .cause = error });
	if (text::js_trim(*markdown).empty()) throw SourceReaderError(source_, "review Markdown is empty", { .locator = descriptor.locator });

	const std::string manifest_json = json::stringify(manifest.raw, 2);
	std::optional<std::string> title = first_markdown_heading(*markdown);
	if (!title) {
		if (const auto* repo = manifest.raw.find("repo"); repo != nullptr && repo->is_string()) title = repo->as_string();
	}
	SourceDocument document{ descriptor, source_ref_for(descriptor), std::move(title),
		"# Review metadata\n\n```json\n" + manifest_json + "\n```\n\n# Review document\n\n" + *markdown, json::Value::object() };
	document.metadata.set("manifest", std::move(manifest.raw));
	return document;
}

//latest.json が指す日付ディレクトリが無い (古いレビューが整理された・まだ書き出されていない) のは「読むものが無い」で
//エラーではない。throw すると 1 プロジェクトの状態で review ソース全体が毎 run 失敗する (Memoria #696 と同じ失敗形)
std::vector<FileEntry> ReviewReader::list_latest_markdown(const std::string& directory) const {
	try {
		return list_files_recursively(source_, directory, [](const std::string& locator) { return lowercase_ends_with(locator, ".md"); });
	} catch (const SourceReaderError& error) {
		if (is_missing_entry(error.cause())) return {};
		throw;
	}
}

ReviewReader::Manifest ReviewReader::read_manifest(const std::string& locator) const {
	const auto manifest_path = resolve_source_file(source_, root_directory_, locator);
	std::error_code error;
	const auto text = read_text_file(manifest_path, error);
	if (!text) throw SourceReaderError(source_, "cannot read latest.json", { .locator = locator, .cause = error });
	json::Value raw;
	try {
		raw = json::parse(*text);
	} catch (const json::ParseError& cause) {
		throw SourceReaderError(source_, "latest.json is malformed", { .locator = locator, .cause_message = cause.what() });
	}
	const auto* date = raw.find("date");
	if (!raw.is_object() || date == nullptr || !date->is_string() || !is_iso_date(date->as_string())) {
		throw SourceReaderError(source_, "latest.json must contain date in YYYY-MM-DD format", { .locator = locator });
	}
	std::string date_text = date->as_string();
	return { std::move(date_text), std::move(raw) };
}

void ReviewReader::assert_descriptor(const SourceDocumentDescriptor& descriptor) const {
	if (descriptor.source != source_ || descriptor.tier != tier()) {
		throw SourceReaderError(source_, "descriptor belongs to another reader", { .locator = descriptor.locator });
	}
}

}
