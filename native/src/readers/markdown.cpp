// Domain: source-readers
//@spec 4. データソースと Tier
#include "readers/markdown.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "text/code_points.hpp"
#include "text/js_number.hpp"
#include "text/js_string.hpp"

namespace gn::readers {
namespace {

using text::is_js_line_terminator;
using text::is_js_space;

//1 行を符号点の並びにしたもの (切り出しのためにバイト位置も持つ)
struct Chars {
	std::string_view text;
	std::vector<std::uint32_t> cps;
	std::vector<std::size_t> offsets;	//cps[i] の開始バイト。末尾に text.size()

	explicit Chars(std::string_view s) : text(s) {
		std::size_t i = 0;
		while (i < s.size()) {
			const auto cp = text::next_code_point(s, i);
			cps.push_back(cp.value);
			offsets.push_back(i);
			i += cp.length;
		}
		offsets.push_back(s.size());
	}

	std::size_t size() const { return cps.size(); }
	std::string slice(std::size_t from, std::size_t to) const { return std::string(text.substr(offsets[from], offsets[to] - offsets[from])); }
	std::size_t leading_space(std::size_t from = 0) const {
		std::size_t i = from;
		while (i < cps.size() && is_js_space(cps[i])) ++i;
		return i - from;
	}
};

std::string strip_byte_order_mark(std::string_view value) {
	if (value.substr(0, 3) == "\xEF\xBB\xBF") value.remove_prefix(3);
	return std::string(value);
}

std::string replace_crlf(std::string_view value) {
	std::string out;
	out.reserve(value.size());
	for (std::size_t i = 0; i < value.size(); ++i) {
		if (value[i] == '\r' && i + 1 < value.size() && value[i + 1] == '\n') continue;
		out.push_back(value[i]);
	}
	return out;
}

std::vector<std::string> split_lines(std::string_view text) {
	std::vector<std::string> lines;
	std::size_t start = 0;
	while (true) {
		const auto end = text.find('\n', start);
		if (end == std::string_view::npos) {
			lines.emplace_back(text.substr(start));
			return lines;
		}
		lines.emplace_back(text.substr(start, end - start));
		start = end + 1;
	}
}

bool starts_with(std::string_view s, std::string_view prefix) { return s.substr(0, prefix.size()) == prefix; }

//  /^(#{1,6})\s+(.+?)\s*#*\s*$/ の一致。戻り値は (#の数, 2 番目の組をそのまま)
std::optional<std::pair<int, std::string>> match_heading(std::string_view line) {
	const Chars chars(line);
	std::size_t hashes = 0;
	while (hashes < chars.size() && chars.cps[hashes] == '#') ++hashes;
	//#{1,6} の後は空白でなければならない (7 個以上なら後戻りしても # が残る)
	if (hashes == 0 || hashes > 6 || hashes >= chars.size() || !is_js_space(chars.cps[hashes])) return std::nullopt;
	const std::size_t base = hashes;
	const std::size_t n = chars.size();
	//tail: chars[tail..] が \s*#*\s* に一致する最初の位置 (右から: 末尾の空白 → # → 空白)
	std::size_t tail = n;
	{
		int state = 0;	//0 = 末尾の空白、1 = #、2 = 前の空白
		while (tail > base) {
			const auto cp = chars.cps[tail - 1];
			if (is_js_space(cp)) state = state == 0 ? 0 : 2;
			else if (cp == '#' && state != 2) state = 1;
			else break;
			--tail;
		}
	}
	//\s+ は貪欲に取り、だめなら 1 つずつ返す。(.+?) は最短 (1 文字以上で、残りが tail に入る所まで) で、改行文字を含まない。
	//空白も改行文字になりうる (U+2028 など) ので、start から後ろの最初の改行文字を右から順に持ち、長い行でも 1 度の走査で済ませる
	const std::size_t spaces = chars.leading_space(base);
	std::size_t terminator = base + spaces;
	while (terminator < n && !is_js_line_terminator(chars.cps[terminator])) ++terminator;
	for (std::size_t start = base + spaces; start > base; --start) {
		if (start < n && is_js_line_terminator(chars.cps[start])) terminator = start;
		const std::size_t end = std::max(tail, start + 1);
		if (end <= n && terminator >= end) return std::make_pair(static_cast<int>(hashes), chars.slice(start, end));
	}
	return std::nullopt;
}

bool is_key_char(std::uint32_t cp) {
	return (cp >= 'A' && cp <= 'Z') || (cp >= 'a' && cp <= 'z') || (cp >= '0' && cp <= '9') || cp == '_' || cp == '.' || cp == '-';
}

//  /^([A-Za-z0-9_.-]+):(?:\s*(.*))?$/ (nested なら先頭に \s+)。戻り値は (key, 値の組)
std::optional<std::pair<std::string, std::string>> match_key_value(std::string_view line, bool nested) {
	const Chars chars(line);
	std::size_t i = 0;
	if (nested) {
		i = chars.leading_space();
		if (i == 0) return std::nullopt;
	}
	const std::size_t key_start = i;
	while (i < chars.size() && is_key_char(chars.cps[i])) ++i;
	if (i == key_start || i >= chars.size() || chars.cps[i] != ':') return std::nullopt;
	const std::string key = chars.slice(key_start, i);
	++i;
	//\s* が先頭の空白を全部取る。残り (.*) に改行文字があれば $ まで届かない
	const std::size_t value_start = i + chars.leading_space(i);
	for (std::size_t k = value_start; k < chars.size(); ++k) {
		if (is_js_line_terminator(chars.cps[k])) return std::nullopt;
	}
	return std::make_pair(key, chars.slice(value_start, chars.size()));
}

//  /^\s+-\s+(.+)$/ の組
std::optional<std::string> match_array_item(std::string_view line) {
	const Chars chars(line);
	const std::size_t lead = chars.leading_space();
	if (lead == 0 || lead >= chars.size() || chars.cps[lead] != '-') return std::nullopt;
	const std::size_t after = lead + 1;
	const std::size_t spaces = chars.leading_space(after);
	if (spaces == 0) return std::nullopt;
	std::size_t start = after + spaces;
	if (start == chars.size()) {
		//後ろが全部空白: \s+ が最後の 1 文字を (.+) へ返す (2 文字以上の空白が要る)
		if (spaces < 2) return std::nullopt;
		start = chars.size() - 1;
	}
	for (std::size_t k = start; k < chars.size(); ++k) {
		if (is_js_line_terminator(chars.cps[k])) return std::nullopt;
	}
	return chars.slice(start, chars.size());
}

//  /^\s+-\s+/
bool is_list_item(std::string_view line) {
	const Chars chars(line);
	const std::size_t lead = chars.leading_space();
	if (lead == 0 || lead >= chars.size() || chars.cps[lead] != '-') return false;
	return chars.leading_space(lead + 1) > 0;
}

bool is_blank(std::string_view line) { return text::js_trim(line).empty(); }

std::size_t indent_of(std::string_view line) { return Chars(line).leading_space(); }

std::string line_label(std::size_t index) { return "frontmatter line " + std::to_string(index + 1); }

//1 行の中の配列の入れ子の上限。再帰で読むので置く (Node 版に上限は無い)。手で書く frontmatter には 2 段もまず現れない
constexpr std::size_t MAX_INLINE_LIST_DEPTH = 32;

json::Value parse_yaml_scalar(std::string_view raw_value, std::size_t depth = 0) {
	const std::string value = text::js_trim(raw_value);
	if (!value.empty() && value.front() == '[' && value.back() == ']') {
		if (depth >= MAX_INLINE_LIST_DEPTH) throw FrontmatterError("frontmatter list nests too deeply");
		const std::string inner = text::js_trim(std::string_view(value).substr(1, value.size() >= 2 ? value.size() - 2 : 0));
		json::Value::Array items;
		if (inner.empty()) return json::Value(items);
		std::size_t start = 0;
		while (true) {
			const auto comma = inner.find(',', start);
			items.push_back(parse_yaml_scalar(std::string_view(inner).substr(start, comma == std::string::npos ? std::string::npos : comma - start), depth + 1));
			if (comma == std::string::npos) break;
			start = comma + 1;
		}
		return json::Value(items);
	}
	if (!value.empty() && ((value.front() == '"' && value.back() == '"') || (value.front() == '\'' && value.back() == '\''))) {
		//1 文字の " も両端に当たり、中身は空 (JS の slice(1, -1))
		return json::Value(value.size() >= 2 ? value.substr(1, value.size() - 2) : std::string());
	}
	if (value == "true") return json::Value(true);
	if (value == "false") return json::Value(false);
	if (value == "null" || value == "~") return json::Value();
	const double number = text::js_string_to_number(value);
	if (!value.empty() && std::isfinite(number)) return json::Value(number);
	return json::Value(value);
}

//__proto__ は JS では自前の key にならずに prototype を書き換える。source のファイルにオブジェクトの形を変えさせない
void assert_assignable_key(const std::string& key, std::size_t index) {
	if (key == "__proto__") throw FrontmatterError(line_label(index) + " uses a reserved key: " + key);
}

json::Value parse_nested_object(const std::vector<std::string>& lines, std::size_t start_index, std::size_t& next_index) {
	auto object = json::Value::object();
	const std::size_t base_indent = indent_of(lines[start_index]);
	std::size_t index = start_index;
	while (index < lines.size()) {
		const std::string& line = lines[index];
		if (is_blank(line)) {
			++index;
			continue;
		}
		const std::size_t indent = indent_of(line);
		if (indent < base_indent) break;
		if (indent > base_indent) throw FrontmatterError(line_label(index) + " nests deeper than one level");
		const auto match = match_key_value(line, true);
		if (!match) throw FrontmatterError(line_label(index) + " is not a supported nested key/value");
		const auto& [key, raw_value] = *match;
		if (text::js_trim(raw_value).empty()) throw FrontmatterError("frontmatter nested key has no scalar value: " + key);
		assert_assignable_key(key, index);
		if (object.find(key) != nullptr) throw FrontmatterError("frontmatter nested key is duplicated: " + key);
		object.set(key, parse_yaml_scalar(raw_value));
		++index;
	}
	next_index = index;
	return object;
}

json::Value parse_simple_yaml_object(std::string_view header) {
	auto result = json::Value::object();
	const auto lines = split_lines(header);
	std::optional<std::string> active_array_key;
	std::size_t index = 0;
	while (index < lines.size()) {
		const std::string& line = lines[index];
		if (is_blank(line) || starts_with(text::js_trim_start(line), "#")) {
			++index;
			continue;
		}
		if (const auto item = match_array_item(line); item && active_array_key) {
			auto* existing = result.find(*active_array_key);
			if (existing == nullptr || !existing->is_array()) throw FrontmatterError(line_label(index) + " has an invalid list");
			existing->as_array().push_back(parse_yaml_scalar(*item));
			++index;
			continue;
		}
		const auto key_value = match_key_value(line, false);
		if (!key_value) throw FrontmatterError(line_label(index) + " is not a supported key/value");
		const auto& [key, raw_value] = *key_value;
		assert_assignable_key(key, index);
		if (result.find(key) != nullptr) throw FrontmatterError("frontmatter key is duplicated: " + key);
		active_array_key.reset();
		if (!raw_value.empty()) {
			result.set(key, parse_yaml_scalar(raw_value));
			++index;
			continue;
		}
		//空の値: 次の行で `- item` の配列か、1 段の入れ子のオブジェクト (memory の metadata:) かを見分ける
		const std::string next_line = index + 1 < lines.size() ? lines[index + 1] : std::string();
		if (match_key_value(next_line, true) && !is_list_item(next_line)) {
			std::size_t next_index = 0;
			result.set(key, parse_nested_object(lines, index + 1, next_index));
			index = next_index;
			continue;
		}
		result.set(key, json::Value(json::Value::Array{}));
		active_array_key = key;
		++index;
	}
	return result;
}

}

ParsedFrontmatter parse_frontmatter(std::string_view markdown) {
	const std::string normalized = replace_crlf(strip_byte_order_mark(markdown));
	if (!starts_with(normalized, "---\n")) return { json::Value::object(), normalized };
	const auto end = normalized.find("\n---\n", 4);
	if (end == std::string::npos) throw FrontmatterError("frontmatter opening delimiter has no closing delimiter");
	return { parse_simple_yaml_object(std::string_view(normalized).substr(4, end - 4)), normalized.substr(end + 5) };
}

std::vector<MarkdownSection> parse_markdown_sections(std::string_view markdown) {
	const auto lines = split_lines(replace_crlf(strip_byte_order_mark(markdown)));
	std::vector<MarkdownSection> sections;
	std::optional<std::string> heading;
	int level = 0;
	std::vector<std::string> content_lines;
	std::string fence;

	auto flush = [&] {
		std::string joined;
		for (std::size_t i = 0; i < content_lines.size(); ++i) {
			if (i > 0) joined.push_back('\n');
			joined += content_lines[i];
		}
		std::string content = text::js_trim(joined);
		if (heading || !content.empty()) sections.push_back({ heading, level, std::move(content) });
		content_lines.clear();
	};

	for (const auto& line : lines) {
		const std::string trimmed_start = text::js_trim_start(line);
		if (!fence.empty()) {
			content_lines.push_back(line);
			if (starts_with(trimmed_start, fence)) fence.clear();
			continue;
		}
		if (starts_with(trimmed_start, "```") || starts_with(trimmed_start, "~~~")) {
			fence = trimmed_start.substr(0, 3);
			content_lines.push_back(line);
			continue;
		}
		if (const auto match = match_heading(line)) {
			flush();
			level = match->first;
			heading = text::js_trim(match->second);
			continue;
		}
		content_lines.push_back(line);
	}
	flush();
	return sections;
}

std::optional<std::string> first_markdown_heading(std::string_view markdown) {
	for (auto& section : parse_markdown_sections(markdown)) {
		if (section.heading) return std::move(section.heading);
	}
	return std::nullopt;
}

json::Value sections_to_json(const std::vector<MarkdownSection>& sections) {
	json::Value::Array items;
	for (const auto& section : sections) {
		auto item = json::Value::object();
		item.set("heading", section.heading ? json::Value(*section.heading) : json::Value());
		item.set("level", json::Value(static_cast<double>(section.level)));
		item.set("content", json::Value(section.content));
		items.push_back(std::move(item));
	}
	return json::Value(std::move(items));
}

}
