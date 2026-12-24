// Domain: distillation
//test/fixtures/fake-claude.mjs と同じ振る舞いの偽の claude CLI (claude-cli backend のテスト用)
//  --version: 版を出して 0。--fail-with-stderr: stderr に診断を書いて 1。
//  ほかは stdin を読み、-p・--model・空でない --system-prompt・空でない本文が揃っていれば
//  --echo-request なら {"model","systemPrompt","prompt"} の JSON、無ければ {"ok":true} を stdout に書く
#include <algorithm>
#include <iostream>
#include <iterator>
#include <string>
#include <vector>

#include "json/stringify.hpp"
#include "json/value.hpp"
#include "text/js_string.hpp"

int main(int argc, char** argv) {
	const std::vector<std::string> args(argv + 1, argv + argc);
	auto has = [&](const std::string& flag) { return std::find(args.begin(), args.end(), flag) != args.end(); };
	auto after = [&](const std::string& flag) -> const std::string* {
		const auto found = std::find(args.begin(), args.end(), flag);
		return found == args.end() || found + 1 == args.end() ? nullptr : &*(found + 1);
	};
	if (has("--version")) {
		std::cout << "fake-claude 1.0.0\n";
		return 0;
	}
	if (has("--fail-with-stderr")) {
		std::cerr << "simulated private CLI diagnostic\n";
		return 1;
	}
	const std::string prompt((std::istreambuf_iterator<char>(std::cin)), std::istreambuf_iterator<char>());
	const std::string* system_prompt = after("--system-prompt");
	const std::string* model = after("--model");
	if (!has("-p") || model == nullptr || system_prompt == nullptr || gn::text::js_trim(*system_prompt).empty() || gn::text::js_trim(prompt).empty()) {
		std::cerr << "invalid fake Claude invocation\n";
		return 2;
	}
	if (has("--echo-request")) {
		auto echo = gn::json::Value::object();
		echo.set("model", *model);
		echo.set("systemPrompt", *system_prompt);
		echo.set("prompt", prompt);
		std::cout << gn::json::stringify(echo);
	} else {
		std::cout << R"({"ok":true})";
	}
	return 0;
}
