// Domain: cli-and-eval
//@spec Genius API / 設定 / CLI
#include "commands/parse_args.hpp"

#include <algorithm>
#include <deque>

#include "text/js_string.hpp"

namespace gn::commands {
namespace {

using Options = std::vector<OptionSpec>;

const OptionSpec* find_option(const Options& options, std::string_view name) {
	const auto found = std::ranges::find(options, name, &OptionSpec::name);
	return found == options.end() ? nullptr : &*found;
}

//短い形に当たる長い名前。無ければ短い文字のまま (知らない option として後で落ちる)
std::string_view long_name(const Options& options, std::string_view short_name) {
	const auto found = std::ranges::find_if(options, [&](const OptionSpec& option) { return !option.short_name.empty() && option.short_name == short_name; });
	return found == options.end() ? short_name : found->name;
}

bool takes_value(const Options& options, std::string_view name) {
	const OptionSpec* option = find_option(options, name);
	return option != nullptr && option->takes_value;
}

//UTF-8 の 1 文字の長さ
std::size_t char_size(std::string_view text) {
	std::size_t size = 1;
	while (size < text.size() && (static_cast<unsigned char>(text[size]) & 0xC0) == 0x80) ++size;
	return size;
}

struct Token {
	bool is_option = false;
	std::string name;		//option の長い名前
	std::string raw_name;	//書かれた形 ("--name" か "-n")
	std::optional<std::string> value;	//option の値、または位置引数
	bool inline_value = false;	//"--name=value" か "-nvalue"
};

class Tokenizer {
public:
	Tokenizer(std::span<const std::string> args, const Options& options) : options_(options), rest_(args.begin(), args.end()) {}

	std::vector<Token> run() {
		while (!rest_.empty()) {
			const std::string arg = std::move(rest_.front());
			rest_.pop_front();
			if (arg == "--") {
				for (std::string& positional : rest_) push_positional(std::move(positional));
				break;
			}
			if (arg.size() > 2 && arg.starts_with("--")) read_long(arg);
			else if (arg.size() > 1 && arg[0] == '-') read_short(arg);
			else push_positional(arg);
		}
		return std::move(tokens_);
	}

private:
	void push_positional(std::string value) { tokens_.push_back({ .is_option = false, .name = {}, .raw_name = {}, .value = std::move(value) }); }

	//値を取る option なら次の引数を値にする ("-" で始まっていても取り、後の検査で断る)
	void push_option(std::string_view name, std::string raw_name) {
		Token token{ .is_option = true, .name = std::string(name), .raw_name = std::move(raw_name), .value = std::nullopt };
		if (takes_value(options_, name) && !rest_.empty()) {
			token.value = std::move(rest_.front());
			rest_.pop_front();
		}
		tokens_.push_back(std::move(token));
	}
	void push_inline(std::string_view name, std::string raw_name, std::string value) {
		tokens_.push_back({ .is_option = true, .name = std::string(name), .raw_name = std::move(raw_name), .value = std::move(value), .inline_value = true });
	}

	void read_long(const std::string& arg) {
		const std::size_t equal = arg.find('=', 3);
		if (equal == std::string::npos) return push_option(std::string_view(arg).substr(2), arg);
		//名前は最初の "=" の前まで ("--=x=y" のような形は Node 版でも名前が空になる)
		const std::size_t first = arg.find('=');
		const std::string name = arg.substr(2, first - 2);
		push_inline(name, "--" + name, arg.substr(first + 1));
	}

	void read_short(const std::string& arg) {
		const std::string_view body = std::string_view(arg).substr(1);
		const std::string_view first = body.substr(0, char_size(body));
		const std::string_view name = long_name(options_, first);
		if (first.size() == body.size()) return push_option(name, arg);
		if (takes_value(options_, name)) return push_inline(name, "-" + std::string(first), std::string(body.substr(first.size())));
		//"-abc" は "-a -b -c"。途中に値を取るものがあれば、残りはその値
		std::vector<std::string> expanded;
		for (std::string_view rest = body; !rest.empty();) {
			const std::string_view flag = rest.substr(0, char_size(rest));
			const bool last = flag.size() == rest.size();
			if (!last && takes_value(options_, long_name(options_, flag))) {
				expanded.push_back("-" + std::string(rest));
				break;
			}
			expanded.push_back("-" + std::string(flag));
			rest.remove_prefix(flag.size());
		}
		rest_.insert(rest_.begin(), expanded.begin(), expanded.end());
	}

	const Options& options_;
	std::deque<std::string> rest_;
	std::vector<Token> tokens_;
};

void check_option(const Options& options, const Token& token, bool allow_positionals) {
	const OptionSpec* option = find_option(options, token.name);
	if (option == nullptr) {
		std::string message = "Unknown option '" + token.raw_name + "'";
		if (allow_positionals) {
			message += ". To specify a positional argument starting with a '-', place it at the end of the command after '--', as in '-- "
				+ text::json_stringify_string(token.raw_name);
		}
		throw UsageError(message);
	}
	const std::string both = (option->short_name.empty() ? "" : "-" + std::string(option->short_name) + ", ") + "--" + std::string(option->name);
	if (option->takes_value && !token.value) throw UsageError("Option '" + both + " <value>' argument missing");
	if (!option->takes_value && token.value) throw UsageError("Option '" + both + "' does not take an argument");
	if (token.value && !token.inline_value && token.value->size() > 1 && token.value->starts_with('-')) {
		const std::string example = token.raw_name.starts_with("--") ? "'" + token.raw_name + "=-XYZ'"
																	: "'--" + token.name + "=-XYZ' or '" + token.raw_name + "-XYZ'";
		throw UsageError("Option '" + token.raw_name + "' argument is ambiguous.\nDid you forget to specify the option argument for '" + token.raw_name
			+ "'?\nTo specify an option argument starting with a dash use " + example + ".");
	}
}

}

std::optional<std::string> ParsedArgs::value(std::string_view name) const {
	const auto found = values.find(name);
	return found == values.end() ? std::nullopt : std::optional(found->second);
}

ParsedArgs parse_args(std::span<const std::string> args, std::initializer_list<OptionSpec> specs, bool allow_positionals) {
	const Options options(specs);
	ParsedArgs parsed;
	for (Token& token : Tokenizer(args, options).run()) {
		if (!token.is_option) {
			if (!allow_positionals) throw UsageError("Unexpected argument '" + *token.value + "'. This command does not take positional arguments");
			parsed.positionals.push_back(std::move(*token.value));
			continue;
		}
		check_option(options, token, allow_positionals);
		if (token.value) parsed.values.insert_or_assign(token.name, std::move(*token.value));
		else parsed.flags.insert(token.name);
	}
	return parsed;
}

}
