// Domain: source-readers
#include "readers/line_reader.hpp"

#include <cerrno>

#include "text/utf8_decode.hpp"

#ifdef _WIN32
#include <cwchar>
#include <filesystem>
#endif

namespace gn::readers {
namespace {

FILE* open_binary(const std::string& path) {
#ifdef _WIN32
	const std::filesystem::path p(std::u8string(path.begin(), path.end()));
	FILE* file = nullptr;
	if (_wfopen_s(&file, p.c_str(), L"rb") != 0) return nullptr;
	return file;
#else
	return std::fopen(path.c_str(), "rb");
#endif
}

constexpr std::size_t CHUNK = 65536;

}

LineReader::LineReader(const std::string& path) : file_(open_binary(path), &std::fclose) {
	if (!file_) throw std::system_error(errno, std::generic_category(), "cannot open " + path);
}

bool LineReader::fill() {
	if (eof_) return false;
	buffer_.erase(0, position_);
	position_ = 0;
	char chunk[CHUNK];
	const std::size_t read = std::fread(chunk, 1, sizeof(chunk), file_.get());
	if (read < sizeof(chunk)) {
		if (std::ferror(file_.get()) != 0) throw std::system_error(errno != 0 ? errno : EIO, std::generic_category(), "cannot read");
		eof_ = true;
	}
	buffer_.append(chunk, read);
	return read > 0;
}

std::optional<std::string> LineReader::next() {
	std::size_t scan = position_;
	while (true) {
		const auto end = buffer_.find_first_of("\r\n", scan);
		if (end != std::string::npos) {
			//\r の直後の \n はまだ読んでいないかもしれない (crlfDelay: Infinity は \r\n を 1 つの区切りとする)
			if (buffer_[end] == '\r' && end + 1 == buffer_.size() && !eof_) {
				const std::size_t offset = end - position_;
				fill();
				scan = position_ + offset;
				continue;
			}
			std::string line = text::decode_utf8_lossy(std::string_view(buffer_).substr(position_, end - position_));
			position_ = end + 1;
			if (buffer_[end] == '\r' && position_ < buffer_.size() && buffer_[position_] == '\n') ++position_;
			return line;
		}
		const std::size_t offset = buffer_.size() - position_;
		if (!fill()) {
			if (position_ >= buffer_.size()) return std::nullopt;
			std::string line = text::decode_utf8_lossy(std::string_view(buffer_).substr(position_));
			position_ = buffer_.size();
			return line;
		}
		scan = position_ + offset;
	}
}

}
