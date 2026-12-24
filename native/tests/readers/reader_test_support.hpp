// Domain: source-readers
#pragma once
//リーダのテストの道具: TS の test/fixtures/readers の場所とファイル書き出し
#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>

#include "../check.hpp"

namespace gn::test {

//TS のテストと同じ fixture を読む (CMake が GN_READER_FIXTURES に test/fixtures/readers を渡す)
inline std::string reader_fixture(const std::string& name) { return std::string(GN_READER_FIXTURES) + "/" + name; }

inline void write_text(const std::filesystem::path& path, const std::string& content) {
	std::filesystem::create_directories(path.parent_path());
	std::ofstream file(path, std::ios::binary);
	file << content;
	if (!file) throw Failure("cannot write " + path.string());
}

//ファイルの mtime を epoch からの ms にする (TS の utimes(path, date, date))
inline void set_mtime_ms(const std::filesystem::path& path, long long ms) {
	const auto sys = std::chrono::sys_time<std::chrono::milliseconds>(std::chrono::milliseconds(ms));
	std::filesystem::last_write_time(path, std::chrono::clock_cast<std::chrono::file_clock>(sys));
}

}
