// Domain: elegantia-route
#include "elegantia/catalog_port.hpp"

#include <cctype>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "config/errors.hpp"
#include "text/ascii_integer.hpp"
#include "text/js_string.hpp"
#include "augur/contract_runtime.hpp" /* augur-inject:import:fa2403c4 */
#include "../contracts/catalog_port.contract.hpp" /* augur-inject:contract-predicate:e7e87561 */

namespace gn::elegantia {
namespace {

using config::ConfigError;
using Item = std::map<std::string, std::string, std::less<>>;

//行の中の正規表現の \s は ASCII の空白として読む (catalog は ASCII で書かれる)。行頭の字下げと前後の空白は JS と同じ trim
bool is_space(char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v'; }

//行に分ける (/\r?\n/)
std::vector<std::string_view> split_lines(std::string_view text) {
	std::vector<std::string_view> lines;
	std::size_t start = 0;
	for (;;) {
		const std::size_t nl = text.find('\n', start);
		std::string_view line = text.substr(start, nl == std::string_view::npos ? std::string_view::npos : nl - start);
		if (nl != std::string_view::npos && !line.empty() && line.back() == '\r') line.remove_suffix(1);
		lines.push_back(line);
		if (nl == std::string_view::npos) break;
		start = nl + 1;
	}
	return lines;
}

//^services:\s*(#.*)?$
bool is_services_header(std::string_view line) {
	if (line.substr(0, 9) != "services:") return false;
	const std::string rest = text::js_trim_start(line.substr(9));
	return rest.empty() || rest.front() == '#';
}

//^([A-Za-z_][\w-]*):\s*(.*)$
bool split_key_value(std::string_view text, std::string& key, std::string_view& value) {
	if (text.empty()) return false;
	const auto head = static_cast<unsigned char>(text[0]);
	if (!(std::isalpha(head) || text[0] == '_')) return false;
	std::size_t i = 1;
	while (i < text.size() && (std::isalnum(static_cast<unsigned char>(text[i])) || text[i] == '_' || text[i] == '-')) ++i;
	if (i >= text.size() || text[i] != ':') return false;
	key = std::string(text.substr(0, i));
	value = text.substr(i + 1);
	while (!value.empty() && is_space(value.front())) value.remove_prefix(1);
	return true;
}

//空白に続く "#" から後ろを落とす (/\s#/)
std::string_view strip_comment(std::string_view value) {
	for (std::size_t i = 1; i < value.size(); ++i) {
		if (value[i] == '#' && is_space(value[i - 1])) return value.substr(0, i - 1);
	}
	return value;
}

//^(["'])(.*)\1$
std::string_view strip_quotes(std::string_view value) {
	if (value.size() >= 2 && (value.front() == '"' || value.front() == '\'') && value.back() == value.front()) {
		return value.substr(1, value.size() - 2);
	}
	return value;
}

void add_scalar(Item& target, std::string_view text) {
	std::string key;
	std::string_view raw;
	if (!split_key_value(text, key, raw)) return;
	const std::string trimmed = text::js_trim(strip_comment(raw));
	const std::string_view value = strip_quotes(trimmed);
	if (!value.empty()) target[key] = std::string(value);
}

std::vector<Item> read_service_items(std::string_view catalog_text) {
	const auto lines = split_lines(catalog_text);
	std::size_t start = 0;
	while (start < lines.size() && !is_services_header(lines[start])) ++start;
	if (start == lines.size()) throw ConfigError("Excubitor catalog has no top-level services list");

	std::vector<Item> items;
	std::optional<std::size_t> list_indent;
	std::size_t key_indent = 0;
	bool has_current = false;
	for (std::size_t n = start + 1; n < lines.size(); ++n) {
		const std::string_view line = lines[n];
		const std::string body = text::js_trim_start(line);
		if (body.empty() || body.front() == '#') continue;
		//字下げは TS と同じく UTF-16 の単位で数える (line.length - line.trimStart().length)
		const std::size_t indent = text::utf16_length(line.substr(0, line.size() - body.size()));
		if (indent == 0) break;
		//^(\s*)-\s+(.*)$ (字下げの後ろに "-" と 1 つ以上の空白)
		if (body.size() >= 2 && body[0] == '-' && is_space(body[1]) && (!list_indent || indent == *list_indent)) {
			list_indent = indent;
			key_indent = indent + 2;
			items.emplace_back();
			has_current = true;
			add_scalar(items.back(), text::js_trim_start(std::string_view(body).substr(1)));
			continue;
		}
		if (has_current && indent == key_indent) add_scalar(items.back(), text::js_trim(line));
	}
	return items;
}

}

int catalog_service_port(std::string_view catalog_text, std::string_view code) { return ::augur::invoke_observed(::augur::ContractSpec{"C-8", "395fd473", "src/elegantia/catalog_port.cpp:117"}, contracts::catalog_service_port_checks, [&]() -> int { /* augur-inject:contract-wrap:395fd473 */
	const std::string name(code);
	//match は items の要素を指すので、items はループの後まで生きている変数に持つ
	const std::vector<Item> items = read_service_items(catalog_text);
	const Item* match = nullptr;
	for (const auto& item : items) {
		const auto found = item.find("code");
		if (found == item.end() || found->second != code) continue;
		if (match != nullptr) throw ConfigError("Excubitor catalog declares service \"" + name + "\" more than once");
		match = &item;
	}
	if (match == nullptr) throw ConfigError("Excubitor catalog has no service with code \"" + name + "\"");
	const auto raw = match->find("port");
	if (raw == match->end()) throw ConfigError("Excubitor catalog service \"" + name + "\" has no port");
	for (const char c : raw->second) {
		if (c < '0' || c > '9') throw ConfigError("Excubitor catalog service \"" + name + "\" has a non-numeric port");
	}
	//YAML 1.1 は先頭 0 の数を 8 進数として読むので、10 進に読むと食い違う。推測せず断る (Node 版も同じ)
	const std::string_view digits = raw->second;
	if (digits.size() > 1 && digits.front() == '0') {
		throw ConfigError("Excubitor catalog service \"" + name + "\" has a port with a leading zero (ambiguous: YAML 1.1 reads it as octal)");
	}
	//空と、int に収まらない桁数も範囲外として断る
	const int port = text::parse_ascii_integer<int>(digits).value_or(0);
	if (port < 1 || port > 65535) throw ConfigError("Excubitor catalog service \"" + name + "\" has an out-of-range port");
	return port;
}, catalog_text, code); /* augur-inject:contract-end:395fd473 */ }

}
