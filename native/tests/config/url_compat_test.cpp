// Domain: configuration
//Node 版 (WHATWG URL) と C++ 版の URL 検査の突き合わせ
//  tests/tools/url-cases.ts が url_cases.txt の各入力を Node 版に通した結果 (GN_URL_CASES_JSON) を読み、
//  1. C++ 版が受けたものは、Node 版も受けて同じ文字列に正規化している
//  2. Node 版が断ったものは、C++ 版も断る (C++ 版が緩くなっていない)
//  3. C++ 版だけが断るものは、「普通の形でない」(http_url.hpp の方針) という理由で断っている
//を確かめる
#include <cstdlib>
#include <fstream>
#include <functional>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

#include <portus/json.hpp>

#include "check.hpp"
#include "config/allowed_origin.hpp"
#include "config/errors.hpp"
#include "config/loopback_url.hpp"

namespace {

struct Outcome {
	bool ok = false;
	std::string text;	//ok なら正規化した値、そうでなければ理由
};

Outcome run(const std::function<std::string()>& body) {
	try {
		return { true, body() };
	} catch (const gn::config::ConfigError& error) {
		return { false, error.what() };
	}
}

portus::Json load_node_results() {
	const char* path = std::getenv("GN_URL_CASES_JSON");
	if (path == nullptr) throw gn::test::Failure("GN_URL_CASES_JSON is not set (ctest sets it)");
	std::ifstream in(path, std::ios::binary);
	if (!in) throw gn::test::Failure(std::string("cannot read ") + path);
	std::ostringstream text;
	text << in.rdbuf();
	return portus::Json::parse(text.str());
}

//1 つの検査について 1〜3 を確かめ、C++ 版だけが断った件数を数える
void compare(const std::string& input, const char* kind, const portus::Json& node, const Outcome& cpp, int& stricter, std::vector<std::string>& mismatches) {
	const bool node_ok = node.at("ok").as_bool();
	const std::string where = std::string(kind) + " \"" + input + "\": ";
	if (cpp.ok) {
		if (!node_ok) {
			mismatches.push_back(where + "C++ accepted (" + cpp.text + ") but Node rejected: " + node.at("error").as_string());
		} else if (cpp.text != node.at("value").as_string()) {
			mismatches.push_back(where + "C++ normalized to " + cpp.text + " but Node to " + node.at("value").as_string());
		}
		return;
	}
	if (node_ok) {
		if (cpp.text.find("must be a plain absolute URL") == std::string::npos) {
			mismatches.push_back(where + "only C++ rejected, and not as an unsupported form: " + cpp.text);
		} else {
			++stricter;
		}
	}
}

}

GN_TEST("C++ accepts only what Node accepts, normalizes it identically, and rejects every URL Node rejects") {
	const portus::Json results = load_node_results();
	GN_CHECK(results.items().size() > 50);
	int stricter = 0;
	std::vector<std::string> mismatches;
	for (const auto& entry : results.items()) {
		const std::string input = entry.at("input").as_string();
		compare(input, "loopback", entry.at("loopback"), run([&] { return gn::config::normalize_loopback_http_url(input, "url"); }), stricter, mismatches);
		compare(input, "origin", entry.at("origin"), run([&] { return gn::config::normalize_allowed_origin(input, "url"); }), stricter, mismatches);
	}
	if (!mismatches.empty()) {
		std::string all;
		for (const auto& m : mismatches) all += "\n     " + m;
		throw gn::test::Failure(std::to_string(mismatches.size()) + " mismatches:" + all);
	}
	std::cout << "     (" << stricter << " checks rejected only by C++ as unsupported forms)\n";
}

GN_TEST_MAIN()
