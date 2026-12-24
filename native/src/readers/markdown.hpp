// Domain: source-readers
#pragma once
//Markdown の見出しの区切りと frontmatter (src/readers/markdown.ts)
//  TS の正規表現 (\s は JS の空白、. は改行文字に一致しない、後戻りする) と同じ結果になるよう、符号点で同じ判定をする
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "json/value.hpp"

namespace gn::readers {

struct MarkdownSection {
	std::optional<std::string> heading;
	int level = 0;
	std::string content;

	bool operator==(const MarkdownSection&) const = default;
};

struct ParsedFrontmatter {
	json::Value attributes = json::Value::object();
	std::string body;
};

//frontmatter が読めない (閉じが無い・対応しない形)。TS の Error に当たる
class FrontmatterError : public std::runtime_error {
public:
	using std::runtime_error::runtime_error;
};

ParsedFrontmatter parse_frontmatter(std::string_view markdown);

std::vector<MarkdownSection> parse_markdown_sections(std::string_view markdown);

std::optional<std::string> first_markdown_heading(std::string_view markdown);

//metadata.sections の形 ([{heading, level, content}, ...])
json::Value sections_to_json(const std::vector<MarkdownSection>& sections);

}
