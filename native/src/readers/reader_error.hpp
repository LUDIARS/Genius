// Domain: source-readers
#pragma once
//リーダの失敗 (src/readers/reader-error.ts)。文面は "[<source>] <message>"
#include <optional>
#include <stdexcept>
#include <string>
#include <system_error>

namespace gn::readers {

struct ReaderErrorOptions {
	std::optional<std::string> locator{};
	std::error_code cause{};		//ファイル操作の失敗の理由 (無ければ空)
	std::string cause_message{};	//cause の説明 (JSON の構文エラーなど、error_code に無いもの)
};

class SourceReaderError : public std::runtime_error {
public:
	SourceReaderError(std::string source, const std::string& message, ReaderErrorOptions options = {})
		: std::runtime_error("[" + source + "] " + message), source_(std::move(source)), options_(std::move(options)) {}

	const std::string& source() const { return source_; }
	const std::optional<std::string>& locator() const { return options_.locator; }
	const std::error_code& cause() const { return options_.cause; }
	const std::string& cause_message() const { return options_.cause_message; }

private:
	std::string source_;
	ReaderErrorOptions options_;
};

//リーダの呼び出しが、上限の時間までに戻らなかった
class SourceReaderTimeout : public SourceReaderError {
public:
	using SourceReaderError::SourceReaderError;
};

}
