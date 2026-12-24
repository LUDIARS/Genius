// Domain: elegantia-route
#pragma once
//C-8 catalog_service_port(catalog_text, code): 返す port は 1〜65535 で、catalog の本文がそのサービスの port として
//実際に書いているもの (src/contracts/catalog-port.contract.ts の C++ 版)
#include <string>
#include <string_view>

#include "augur/contract_runtime.hpp"

namespace contracts {
namespace catalog_port_detail {

//  /^[ ]+port:[ ]*["']?<port>["']?[ ]*(#.*)?\r?$/m の行があるか
inline bool declares_port(std::string_view text, int port) {
	const std::string digits = std::to_string(port);
	std::size_t start = 0;
	while (start <= text.size()) {
		std::size_t end = text.find('\n', start);
		if (end == std::string_view::npos) end = text.size();
		std::string_view line = text.substr(start, end - start);
		if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
		std::size_t i = 0;
		while (i < line.size() && line[i] == ' ') ++i;
		if (i > 0 && line.substr(i, 5) == "port:") {
			i += 5;
			while (i < line.size() && line[i] == ' ') ++i;
			if (i < line.size() && (line[i] == '"' || line[i] == '\'')) ++i;
			if (line.substr(i, digits.size()) == digits) {
				i += digits.size();
				if (i < line.size() && (line[i] == '"' || line[i] == '\'')) ++i;
				while (i < line.size() && line[i] == ' ') ++i;
				if (i == line.size() || line[i] == '#') return true;
			}
		}
		start = end + 1;
	}
	return false;
}

}

inline const auto catalog_service_port_checks = augur::post_only([](int result, std::string_view catalog_text, std::string_view code) -> augur::Verdict {
	if (result < 1 || result > 65'535) return augur::fail("the port must be an integer between 1 and 65535");
	if (!catalog_port_detail::declares_port(catalog_text, result)) return augur::fail("the port must be declared in the catalog");
	if (catalog_text.find(code) == std::string_view::npos) return augur::fail("the catalog must contain the requested service code");
	return augur::pass();
});

}
