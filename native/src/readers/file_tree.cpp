// Domain: source-readers
#include "readers/file_tree.hpp"

#include <algorithm>
#include <filesystem>

#include "config/paths.hpp"
#include "readers/file_stat.hpp"
#include "readers/reader_error.hpp"
#include "text/code_points.hpp"
#include "text/utf8_decode.hpp"

namespace gn::readers {
namespace {

namespace fs = std::filesystem;

std::string to_utf8(const fs::path& path) {
#ifdef _WIN32
	const auto text = path.u8string();
	return std::string(text.begin(), text.end());
#else
	return path.string();
#endif
}

fs::path from_utf8(const std::string& path) {
#ifdef _WIN32
	return fs::path(std::u8string(path.begin(), path.end()));
#else
	return fs::path(path);
#endif
}

struct DirectoryItem {
	std::string name;	//Node と同じく UTF-8 として読んだ名前 (不正なバイトは U+FFFD。そのパスは開けない)
	bool is_directory = false;
	bool is_file = false;
};

std::vector<DirectoryItem> read_directory(const std::string& source, const std::string& directory) {
	std::error_code error;
	fs::directory_iterator it(from_utf8(directory), error);
	if (error) {
		throw SourceReaderError(source, "cannot open source directory: " + directory, { .cause = error });
	}
	std::vector<DirectoryItem> items;
	for (const fs::directory_iterator end; it != end; it.increment(error)) {
		//dirent の型 (シンボリックリンクは辿らない) で分ける。Node の Dirent.isDirectory / isFile と同じ
		const auto status = it->symlink_status(error);
		if (error) break;
		items.push_back({ text::decode_utf8_lossy(to_utf8(it->path().filename())), fs::is_directory(status), fs::is_regular_file(status) });
	}
	if (error) {
		throw SourceReaderError(source, "cannot enumerate source directory: " + directory, { .cause = error });
	}
	std::stable_sort(items.begin(), items.end(), [](const DirectoryItem& left, const DirectoryItem& right) {
		return text::js_compare(left.name, right.name) < 0;
	});
	return items;
}

void visit(const std::string& source, const std::string& directory, const std::string& prefix,
	const std::function<bool(const std::string&)>& accepts, std::vector<FileEntry>& files) {
	for (const auto& item : read_directory(source, directory)) {
		const std::string absolute_path = join_path(directory, item.name);
		const std::string locator = prefix.empty() ? item.name : prefix + "/" + item.name;
		if (item.is_directory) {
			visit(source, absolute_path, locator, accepts, files);
			continue;
		}
		if (!item.is_file) continue;
		if (!accepts(locator)) continue;
		std::error_code error;
		const auto stat = stat_path(absolute_path, error);
		if (!stat) {
			throw SourceReaderError(source, "cannot stat source document: " + locator, { .locator = locator, .cause = error });
		}
		files.push_back({ absolute_path, locator, stat->mtime_ms, stat->size_bytes });
	}
}

}

bool lowercase_ends_with(std::string_view value, std::string_view suffix) {
	if (value.size() < suffix.size()) return false;
	for (std::size_t i = 0; i < suffix.size(); ++i) {
		char c = value[value.size() - suffix.size() + i];
		if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
		if (c != suffix[i]) return false;
	}
	return true;
}

std::string join_path(const std::string& directory, const std::string& name) {
	if (!directory.empty() && (directory.back() == '/' || directory.back() == static_cast<char>(fs::path::preferred_separator))) {
		return directory + name;
	}
	return directory + static_cast<char>(fs::path::preferred_separator) + name;
}

std::string resolve_root(const std::string& root_directory) { return config::resolve_path(root_directory); }

std::vector<FileEntry> list_files_recursively(const std::string& source, const std::string& root_directory,
	const std::function<bool(const std::string&)>& accepts) {
	const std::string root = resolve_root(root_directory);
	assert_directory(source, root);
	std::vector<FileEntry> files;
	visit(source, root, "", accepts, files);
	return files;
}

void assert_directory(const std::string& source, const std::string& directory) {
	std::error_code error;
	const auto stat = stat_path(directory, error);
	if (!stat) throw SourceReaderError(source, "source directory is unavailable: " + directory, { .cause = error });
	if (!stat->is_directory) throw SourceReaderError(source, "source path is not a directory: " + directory);
}

std::string resolve_source_file(const std::string& source, const std::string& root_directory, const std::string& locator) {
	if (locator.empty() || locator.find('\0') != std::string::npos) {
		throw SourceReaderError(source, "document locator is invalid", { .locator = locator });
	}
	const std::string root = resolve_root(root_directory);
	//path.resolve(root, ...locator.split("/")) と同じに畳む。.. は root より上へも上がれる (戻ってくれば root の下)
	const fs::path root_path = from_utf8(root);
	std::vector<std::string> root_parts;
	for (const auto& part : root_path.relative_path()) {
		if (!part.empty()) root_parts.push_back(to_utf8(part));
	}
	std::vector<std::string> parts = root_parts;
	auto apply = [&](const std::string& piece) {
		if (piece.empty() || piece == ".") return;
		if (piece == "..") {
			if (!parts.empty()) parts.pop_back();
			return;
		}
		parts.push_back(piece);
	};
	bool other_drive = false;
	std::size_t start = 0;
	while (start <= locator.size()) {
		std::size_t end = locator.find('/', start);
		if (end == std::string::npos) end = locator.size();
		std::string segment = locator.substr(start, end - start);
		start = end + 1;
#ifdef _WIN32
		//Windows の path.resolve は \ も区切りとして扱い、ドライブ (C:) や \ で始まる部品は root を離れる
		if (segment.find(':') != std::string::npos || (!segment.empty() && segment.front() == '\\')) other_drive = true;
		std::replace(segment.begin(), segment.end(), '\\', '/');
		std::size_t inner = 0;
		while (inner <= segment.size()) {
			std::size_t stop = segment.find('/', inner);
			if (stop == std::string::npos) stop = segment.size();
			apply(segment.substr(inner, stop - inner));
			inner = stop + 1;
		}
#else
		apply(segment);
#endif
	}
	const bool under_root = parts.size() > root_parts.size() && std::equal(root_parts.begin(), root_parts.end(), parts.begin());
	if (other_drive || !under_root) {
		throw SourceReaderError(source, "document locator escapes the source directory", { .locator = locator });
	}
	std::string path = root;
	for (std::size_t i = root_parts.size(); i < parts.size(); ++i) path = join_path(path, parts[i]);
	return path;
}

}
