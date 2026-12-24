// Domain: source-readers
#pragma once
//fs.stat と同じ値を返す (mtimeMs は Node の msFromTimeSpec と同じ計算: sec * 1000 + nsec / 1e6 の double)
//  cursor は mtimeMs で並べて DB に残るので、C++ 版が 1 ulp でも違う値を出すと切り替え後に読み直し・読み落としが起きる
#include <optional>
#include <string>
#include <system_error>

namespace gn::readers {

struct FileStat {
	bool is_file = false;
	bool is_directory = false;
	double mtime_ms = 0;
	double size_bytes = 0;
};

//シンボリックリンクは辿る (fs.stat と同じ)。失敗は error に入れて std::nullopt
std::optional<FileStat> stat_path(const std::string& path, std::error_code& error);

//ENOENT・ENOTDIR (「そこに無い」だけの失敗) か
bool is_missing_entry(const std::error_code& error);

}
