// Domain: source-readers
#pragma once
//ファイルを 1 行ずつ読む。createReadStream(path, "utf8") + readline (crlfDelay: Infinity) と同じ区切り:
//  \r\n・\n・\r だけの 3 つを行の終わりとし、最後の行は空でなければ返す。各行は Node と同じく不正な UTF-8 を U+FFFD にする
//  (\r と \n は UTF-8 の複数バイトの列の中に現れないので、バイトで区切ってから行ごとに直しても結果は同じ)
#include <cstdio>
#include <memory>
#include <optional>
#include <string>
#include <system_error>

namespace gn::readers {

class LineReader {
public:
	//開けなければ std::system_error
	explicit LineReader(const std::string& path);

	//次の行。終わりなら std::nullopt。読めなければ std::system_error
	std::optional<std::string> next();

private:
	bool fill();

	std::unique_ptr<FILE, int (*)(FILE*)> file_;
	std::string buffer_;
	std::size_t position_ = 0;
	bool eof_ = false;
};

}
