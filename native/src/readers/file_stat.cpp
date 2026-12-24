// Domain: source-readers
//@spec 4. データソースと Tier
#include "readers/file_stat.hpp"

#include <cerrno>

#ifdef _WIN32
#include <chrono>
#include <filesystem>
#else
#include <sys/stat.h>
#endif

namespace gn::readers {
namespace {

double ms_from_time_spec(long long sec, long long nsec) {
	return static_cast<double>(sec) * 1000.0 + static_cast<double>(nsec) / 1e6;
}

}

#ifdef _WIN32
std::optional<FileStat> stat_path(const std::string& path, std::error_code& error) {
	namespace fs = std::filesystem;
	error.clear();
	const fs::path p(std::u8string(path.begin(), path.end()));
	const auto status = fs::status(p, error);
	if (error) return std::nullopt;
	FileStat result;
	result.is_file = fs::is_regular_file(status);
	result.is_directory = fs::is_directory(status);
	const auto time = fs::last_write_time(p, error);
	if (error) return std::nullopt;
	//MSVC の file_clock は FILETIME (1601 年からの 100ns)。libuv の uv__filetime_to_timespec と同じに割る
	constexpr long long EPOCH_DIFFERENCE = 116444736000000000LL;
	const long long ticks = time.time_since_epoch().count() - EPOCH_DIFFERENCE;
	long long sec = ticks / 10000000;
	long long rest = ticks % 10000000;
	if (rest < 0) {
		rest += 10000000;
		sec -= 1;
	}
	result.mtime_ms = ms_from_time_spec(sec, rest * 100);
	if (result.is_file) {
		const auto size = fs::file_size(p, error);
		if (error) return std::nullopt;
		result.size_bytes = static_cast<double>(size);
	}
	return result;
}
#else
std::optional<FileStat> stat_path(const std::string& path, std::error_code& error) {
	error.clear();
	struct stat st {};
	if (::stat(path.c_str(), &st) != 0) {
		error = std::error_code(errno, std::generic_category());
		return std::nullopt;
	}
	FileStat result;
	result.is_file = S_ISREG(st.st_mode);
	result.is_directory = S_ISDIR(st.st_mode);
#ifdef __APPLE__
	result.mtime_ms = ms_from_time_spec(st.st_mtimespec.tv_sec, st.st_mtimespec.tv_nsec);
#else
	result.mtime_ms = ms_from_time_spec(st.st_mtim.tv_sec, st.st_mtim.tv_nsec);
#endif
	result.size_bytes = static_cast<double>(st.st_size);
	return result;
}
#endif

bool is_missing_entry(const std::error_code& error) {
	return error == std::errc::no_such_file_or_directory || error == std::errc::not_a_directory;
}

}
