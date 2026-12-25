// Domain: native-foundation
//@spec 4.6 意図した差
#include "json/parse.hpp"

#include <charconv>
#include <cstdint>
#include <limits>

#include "text/js_number.hpp"

namespace gn::json {
namespace {

void append_utf8(std::string& out, std::uint32_t cp) {
	if (cp < 0x80) {
		out.push_back(static_cast<char>(cp));
	} else if (cp < 0x800) {
		out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
		out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
	} else if (cp < 0x10000) {
		out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
		out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
		out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
	} else {
		out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
		out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
		out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
		out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
	}
}

class Parser {
public:
	explicit Parser(std::string_view text) : text_(text) {}

	Value document() {
		Value value = parse_value(0);
		skip_space();
		if (pos_ != text_.size()) fail("unexpected non-whitespace character after JSON");
		return value;
	}

private:
	[[noreturn]] void fail(const std::string& message) const {
		throw ParseError(message + " at position " + std::to_string(pos_));
	}

	void skip_space() {
		while (pos_ < text_.size()) {
			const char c = text_[pos_];
			if (c != ' ' && c != '\t' && c != '\n' && c != '\r') break;
			++pos_;
		}
	}

	bool consume_literal(std::string_view literal) {
		if (text_.substr(pos_, literal.size()) != literal) return false;
		pos_ += literal.size();
		return true;
	}

	Value parse_value(std::size_t depth) {
		if (depth > MAX_PARSE_DEPTH) fail("JSON nests too deeply");
		skip_space();
		if (pos_ >= text_.size()) fail("unexpected end of JSON input");
		const char c = text_[pos_];
		if (c == '{') return parse_object(depth);
		if (c == '[') return parse_array(depth);
		if (c == '"') return Value(parse_string());
		if (c == '-' || (c >= '0' && c <= '9')) return Value(parse_number());
		if (consume_literal("true")) return Value(true);
		if (consume_literal("false")) return Value(false);
		if (consume_literal("null")) return Value();
		fail("unexpected token");
	}

	Value parse_object(std::size_t depth) {
		++pos_;	// {
		Value::Object entries;
		skip_space();
		if (pos_ < text_.size() && text_[pos_] == '}') {
			++pos_;
			return Value::object();
		}
		while (true) {
			skip_space();
			if (pos_ >= text_.size() || text_[pos_] != '"') fail("expected property name");
			std::string key = parse_string();
			skip_space();
			if (pos_ >= text_.size() || text_[pos_] != ':') fail("expected ':' after property name");
			++pos_;
			entries.push_back(Member{ std::move(key), parse_value(depth + 1) });
			skip_space();
			if (pos_ >= text_.size()) fail("unexpected end of JSON input");
			if (text_[pos_] == ',') {
				++pos_;
				continue;
			}
			if (text_[pos_] == '}') {
				++pos_;
				return Value::object_from(std::move(entries));
			}
			fail("expected ',' or '}' after property value");
		}
	}

	Value parse_array(std::size_t depth) {
		++pos_;	// [
		Value::Array items;
		skip_space();
		if (pos_ < text_.size() && text_[pos_] == ']') {
			++pos_;
			return Value(std::move(items));
		}
		while (true) {
			items.push_back(parse_value(depth + 1));
			skip_space();
			if (pos_ >= text_.size()) fail("unexpected end of JSON input");
			if (text_[pos_] == ',') {
				++pos_;
				continue;
			}
			if (text_[pos_] == ']') {
				++pos_;
				return Value(std::move(items));
			}
			fail("expected ',' or ']' after array element");
		}
	}

	std::uint32_t parse_hex4() {
		if (pos_ + 4 > text_.size()) fail("bad Unicode escape");
		std::uint32_t value = 0;
		for (std::size_t i = 0; i < 4; ++i) {
			const char c = text_[pos_ + i];
			value <<= 4;
			if (c >= '0' && c <= '9') value |= static_cast<std::uint32_t>(c - '0');
			else if (c >= 'a' && c <= 'f') value |= static_cast<std::uint32_t>(c - 'a' + 10);
			else if (c >= 'A' && c <= 'F') value |= static_cast<std::uint32_t>(c - 'A' + 10);
			else fail("bad Unicode escape");
		}
		pos_ += 4;
		return value;
	}

	std::string parse_string() {
		++pos_;	// "
		std::string out;
		while (true) {
			if (pos_ >= text_.size()) fail("unterminated string in JSON");
			const auto c = static_cast<unsigned char>(text_[pos_]);
			if (c == '"') {
				++pos_;
				return out;
			}
			if (c < 0x20) fail("bad control character in string literal");
			if (c != '\\') {
				out.push_back(static_cast<char>(c));
				++pos_;
				continue;
			}
			++pos_;
			if (pos_ >= text_.size()) fail("bad escaped character");
			const char e = text_[pos_++];
			switch (e) {
			case '"': out.push_back('"'); break;
			case '\\': out.push_back('\\'); break;
			case '/': out.push_back('/'); break;
			case 'b': out.push_back('\b'); break;
			case 'f': out.push_back('\f'); break;
			case 'n': out.push_back('\n'); break;
			case 'r': out.push_back('\r'); break;
			case 't': out.push_back('\t'); break;
			case 'u': {
				std::uint32_t unit = parse_hex4();
				if (unit >= 0xD800 && unit <= 0xDBFF && text_.substr(pos_, 2) == "\\u") {
					const std::size_t saved = pos_;
					pos_ += 2;
					const std::uint32_t low = parse_hex4();
					if (low >= 0xDC00 && low <= 0xDFFF) {
						append_utf8(out, 0x10000 + ((unit - 0xD800) << 10) + (low - 0xDC00));
						break;
					}
					pos_ = saved;
				}
				//対になっていないサロゲートは UTF-8 にできないので U+FFFD にする (spec/plan/cpp-port.md 4.6)
				append_utf8(out, unit >= 0xD800 && unit <= 0xDFFF ? 0xFFFD : unit);
				break;
			}
			default:
				fail("bad escaped character");
			}
		}
	}

	double parse_number() {
		const std::size_t start = pos_;
		if (text_[pos_] == '-') ++pos_;
		auto digits = [&] {
			const std::size_t from = pos_;
			while (pos_ < text_.size() && text_[pos_] >= '0' && text_[pos_] <= '9') ++pos_;
			return pos_ - from;
		};
		if (pos_ < text_.size() && text_[pos_] == '0') {
			++pos_;
		} else if (digits() == 0) {
			fail("no number after minus sign in JSON");
		}
		if (pos_ < text_.size() && text_[pos_] == '.') {
			++pos_;
			if (digits() == 0) fail("unterminated fractional number in JSON");
		}
		if (pos_ < text_.size() && (text_[pos_] == 'e' || text_[pos_] == 'E')) {
			++pos_;
			if (pos_ < text_.size() && (text_[pos_] == '+' || text_[pos_] == '-')) ++pos_;
			if (digits() == 0) fail("exponent part is missing a number in JSON");
		}
		//文法は確かめたので、値は Number(...) と同じ丸め (範囲外は Infinity / 0)
		return text::js_string_to_number(text_.substr(start, pos_ - start));
	}

	std::string_view text_;
	std::size_t pos_ = 0;
};

}

Value parse(std::string_view text) { return Parser(text).document(); }

}
