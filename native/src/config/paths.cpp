#include "config/paths.hpp"

#include <filesystem>

namespace gn::config {
namespace {

std::string without_trailing_separator(std::filesystem::path path) {
	std::string text = path.lexically_normal().make_preferred().string();
	const std::string root = path.root_path().make_preferred().string();
	while (text.size() > root.size() && (text.back() == '/' || text.back() == '\\')) text.pop_back();
	return text;
}

}

std::string parent_directory(const std::string& path) {
	return without_trailing_separator(std::filesystem::path(path).parent_path());
}

std::string resolve_path(const std::string& base, std::initializer_list<std::string_view> segments) {
	std::filesystem::path path = std::filesystem::absolute(base);
	for (const auto segment : segments) path /= std::filesystem::path(segment);
	return without_trailing_separator(path);
}

std::string resolve_from(const std::string& directory, const std::string& value) {
	if (std::filesystem::path(value).is_absolute()) return value;
	return resolve_path(directory, { value });
}

}
