// Domain: source-readers
#include "readers/text_file.hpp"

#include <cerrno>
#include <cstdio>
#include <memory>

#include "text/utf8_decode.hpp"

#ifdef _WIN32
#include <filesystem>
#include <fstream>
#include <iterator>
#endif

namespace gn::readers {

#ifdef _WIN32
std::optional<std::string> read_text_file(const std::string& path, std::error_code& error) {
	error.clear();
	const std::filesystem::path p(std::u8string(path.begin(), path.end()));
	if (std::filesystem::is_directory(p, error)) {
		error = std::make_error_code(std::errc::is_a_directory);
		return std::nullopt;
	}
	std::ifstream file(p, std::ios::binary);
	if (!file) {
		error = std::make_error_code(std::errc::no_such_file_or_directory);
		return std::nullopt;
	}
	std::string bytes((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
	if (file.bad()) {
		error = std::make_error_code(std::errc::io_error);
		return std::nullopt;
	}
	return text::decode_utf8_lossy(bytes);
}
#else
std::optional<std::string> read_text_file(const std::string& path, std::error_code& error) {
	error.clear();
	const std::unique_ptr<FILE, int (*)(FILE*)> file(std::fopen(path.c_str(), "rb"), &std::fclose);
	if (!file) {
		error = std::error_code(errno, std::generic_category());
		return std::nullopt;
	}
	std::string bytes;
	char buffer[65536];
	while (true) {
		const std::size_t read = std::fread(buffer, 1, sizeof(buffer), file.get());
		bytes.append(buffer, read);
		if (read < sizeof(buffer)) break;
	}
	if (std::ferror(file.get()) != 0) {
		//ディレクトリを fopen すると開けて、読むときに EISDIR になる
		error = std::error_code(errno != 0 ? errno : EIO, std::generic_category());
		return std::nullopt;
	}
	return text::decode_utf8_lossy(bytes);
}
#endif

}
