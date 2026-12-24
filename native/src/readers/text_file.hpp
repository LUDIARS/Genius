// Domain: source-readers
#pragma once
//readFile(path, "utf8") と同じ: 全部読み、不正な UTF-8 は U+FFFD にする (BOM は残す)
#include <optional>
#include <string>
#include <system_error>

namespace gn::readers {

//読めなければ error に理由を入れて std::nullopt
std::optional<std::string> read_text_file(const std::string& path, std::error_code& error);

}
