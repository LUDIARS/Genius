// Domain: cli-and-eval
//@spec Genius API / 設定 / CLI
#pragma once
//node:util の parseArgs (strict: true) と同じ読み方のコマンドラインの引数。値の取り方・短い形・"--" の後・エラーの文面まで揃える
#include <initializer_list>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace gn::commands {

//使い方の誤り。標準エラーへそのまま出す
class UsageError : public std::runtime_error {
public:
	using std::runtime_error::runtime_error;
};

struct OptionSpec {
	std::string_view name;
	bool takes_value = true;	//false なら付けるだけの旗
	std::string_view short_name{};	//1 文字。無ければ空
};

struct ParsedArgs {
	std::map<std::string, std::string, std::less<>> values;	//同じものが 2 度あれば後勝ち
	std::set<std::string, std::less<>> flags;
	std::vector<std::string> positionals;

	std::optional<std::string> value(std::string_view name) const;
	bool flag(std::string_view name) const { return flags.contains(name); }
};

//args は UTF-8 (不正なバイトは入口で U+FFFD にしておく)。誤りは UsageError
ParsedArgs parse_args(std::span<const std::string> args, std::initializer_list<OptionSpec> options, bool allow_positionals);

}
