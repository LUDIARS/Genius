// Domain: native-foundation
#include "json/v8_parse_error.hpp"

#include "json/parse.hpp"
#include "text/js_string.hpp"

namespace gn::json {
namespace {

//報告した時点で走査をやめる。byte が無ければ位置なしの報告
struct Report {
	std::optional<std::size_t> byte;
};

class Scanner {
public:
	explicit Scanner(std::string_view text) : text_(text) {}

	void parse() {
		value(0);
		skip_whitespace();
		if (!at_end()) throw Report{ i_ };	//Unexpected non-whitespace character after JSON
	}

private:
	bool at_end() const { return i_ >= text_.size(); }
	char current() const { return text_[i_]; }
	static bool is_digit(char c) { return c >= '0' && c <= '9'; }
	static bool is_hex(char c) { return is_digit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'); }

	void skip_whitespace() {
		while (!at_end() && (current() == ' ' || current() == '\t' || current() == '\n' || current() == '\r')) ++i_;
	}

	//値の位置: 終わり・値になれない文字は位置なし。json::parse が断る深さ (V8 には無い上限) も位置なし
	void value(std::size_t depth) {
		if (depth > MAX_PARSE_DEPTH) throw Report{};
		skip_whitespace();
		if (at_end()) throw Report{};	//Unexpected end of JSON input
		const char c = current();
		if (c == '"') return string();
		if (c == '-' || is_digit(c)) return number();
		if (c == '{') return object(depth);
		if (c == '[') return array(depth);
		if (c == 't') return literal("true");
		if (c == 'f') return literal("false");
		if (c == 'n') return literal("null");
		throw Report{};	//Unexpected token
	}

	void literal(std::string_view word) {
		for (std::size_t k = 1; k < word.size(); ++k) {
			if (i_ + k >= text_.size()) throw Report{};	//途中で終わった (Unexpected end)
			const char c = text_[i_ + k];
			if (c != word[k]) {
				//V8 は 1 文字の字句として報告する: 数の頭 ('-'・数字) と '"' だけが位置付きの文面になる
				if (c == '-' || is_digit(c) || c == '"') throw Report{ i_ + k };
				throw Report{};
			}
		}
		i_ += word.size();
	}

	void string() {
		++i_;
		while (true) {
			if (at_end()) throw Report{ i_ };	//Unterminated string
			const auto c = static_cast<unsigned char>(current());
			if (c == '"') {
				++i_;
				return;
			}
			if (c == '\\') {
				++i_;
				if (at_end()) throw Report{};	//V8 はここだけ Unexpected end
				const char escape = current();
				if (escape == 'u') {
					++i_;
					for (int k = 0; k < 4; ++k) {
						if (at_end() || !is_hex(current())) throw Report{ i_ };	//Bad Unicode escape
						++i_;
					}
					continue;
				}
				if (std::string_view("\"\\/bfnrt").find(escape) == std::string_view::npos) {
					//V8 は 1 バイトの文字 (U+00FF まで) だけを "Bad escaped character" と報告する。それより大きい文字は
					//字句の誤り (Unexpected token、位置なし)。UTF-8 で U+0080〜U+00FF は 0xC2 / 0xC3 で始まる
					const auto lead = static_cast<unsigned char>(escape);
					if (lead < 0x80 || lead == 0xC2 || lead == 0xC3) throw Report{ i_ };
					throw Report{};
				}
				++i_;
				continue;
			}
			if (c < 0x20) throw Report{ i_ };	//Bad control character in string literal
			++i_;
		}
	}

	void number() {
		if (current() == '-') {
			++i_;
			if (at_end() || !is_digit(current())) throw Report{ i_ };	//No number after minus sign
		}
		if (current() == '0') {
			++i_;
			if (!at_end() && is_digit(current())) throw Report{ i_ };	//Unexpected number (先頭の 0 の後の数字)
		} else {
			while (!at_end() && is_digit(current())) ++i_;
		}
		if (!at_end() && current() == '.') {
			++i_;
			if (at_end() || !is_digit(current())) throw Report{ i_ };	//Unterminated fractional number
			while (!at_end() && is_digit(current())) ++i_;
		}
		if (!at_end() && (current() == 'e' || current() == 'E')) {
			++i_;
			if (!at_end() && (current() == '+' || current() == '-')) ++i_;
			if (at_end() || !is_digit(current())) throw Report{ i_ };	//Exponent part is missing a number
			while (!at_end() && is_digit(current())) ++i_;
		}
	}

	void object(std::size_t depth) {
		++i_;
		skip_whitespace();
		if (!at_end() && current() == '}') {
			++i_;
			return;
		}
		while (true) {
			skip_whitespace();
			if (at_end() || current() != '"') throw Report{ i_ };	//Expected property name or '}' / double-quoted property name
			string();
			skip_whitespace();
			if (at_end() || current() != ':') throw Report{ i_ };	//Expected ':' after property name
			++i_;
			value(depth + 1);
			skip_whitespace();
			if (!at_end() && current() == ',') {
				++i_;
				continue;
			}
			if (!at_end() && current() == '}') {
				++i_;
				return;
			}
			throw Report{ i_ };	//Expected ',' or '}' after property value
		}
	}

	void array(std::size_t depth) {
		++i_;
		skip_whitespace();
		if (!at_end() && current() == ']') {
			++i_;
			return;
		}
		while (true) {
			value(depth + 1);
			skip_whitespace();
			if (!at_end() && current() == ',') {
				++i_;
				continue;
			}
			if (!at_end() && current() == ']') {
				++i_;
				return;
			}
			throw Report{ i_ };	//Expected ',' or ']' after array element
		}
	}

	std::string_view text_;
	std::size_t i_ = 0;
};

}

std::optional<std::size_t> v8_json_error_position(std::string_view text) {
	try {
		Scanner(text).parse();
		return std::nullopt;
	} catch (const Report& report) {
		if (!report.byte) return std::nullopt;
		return text::utf16_length(text.substr(0, *report.byte));
	}
}

}
