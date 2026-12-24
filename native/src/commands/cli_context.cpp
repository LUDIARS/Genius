// Domain: cli-and-eval
#include "commands/cli_context.hpp"

#include <algorithm>
#include <charconv>
#include <stdexcept>

#include "api/input_reader.hpp"
#include "client/local_api_request.hpp"
#include "commands/parse_args.hpp"
#include "domain/safe_integer.hpp"
#include "json/parse.hpp"
#include "json/stringify.hpp"
#include "pg/migrate.hpp"
#include "text/js_string.hpp"
#include "text/js_uri.hpp"

namespace gn::commands {

void CliContext::print(const json::Value& value) const { write_stdout(json::stringify(value, 2) + "\n"); }

std::unique_ptr<portus::DbPool> CliContext::open_database() const {
	auto pool = make_pool();
	(void)pg::run_pg_migrations(*pool, pg::all_pg_migrations(), clock ? clock : clock::Clock(clock::now_ms));
	return pool;
}

json::Value request_json(const CliContext& context, const char* method, const std::string& path, const json::Value* body, const QueryParameters& parameters) {
	std::string url = context.base_url + path;
	char separator = '?';
	for (const auto& [name, value] : parameters) {
		url += separator + text::js_encode_form_component(name) + "=" + text::js_encode_form_component(value);
		separator = '&';
	}
	const portus::FetchResponse response = context.fetch(url, client::local_api_request(method, body));
	if (!response.ok()) throw std::runtime_error("Genius API request failed with HTTP " + std::to_string(response.status));
	try {
		return client::parse_local_api_body(response.body);
	} catch (const json::ParseError&) {
		throw std::runtime_error("Genius API returned invalid JSON");
	}
}

std::string required_option(const std::optional<std::string>& value, std::string_view name) {
	std::string trimmed = value ? text::js_trim(*value) : "";
	if (trimmed.empty()) throw UsageError("--" + std::string(name) + " is required");
	return trimmed;
}

std::int64_t positive_integer(const std::string& raw, const std::string& name, std::optional<std::int64_t> maximum) {
	const std::string positive = name + " must be a positive integer";
	if (raw.empty() || !std::ranges::all_of(raw, [](char c) { return c >= '0' && c <= '9'; })) throw UsageError(positive);
	std::int64_t value = 0;
	const auto [end, code] = std::from_chars(raw.data(), raw.data() + raw.size(), value);
	if (code != std::errc{} || end != raw.data() + raw.size() || !domain::is_positive_safe_integer(value) || (maximum && value > *maximum)) {
		throw UsageError(maximum ? name + " must be an integer from 1 through " + std::to_string(*maximum) : positive);
	}
	return value;
}

std::string choice(const std::string& value, std::string_view name, std::span<const std::string_view> options) {
	api::InputReader reader{ std::string(name) };
	const json::Value input(value);
	const std::optional<std::string> chosen = reader.one_of(&input, options);
	if (!chosen) throw UsageError(reader.joined());
	return *chosen;
}

std::vector<std::string> comma_list(const std::string& raw, const std::string& empty_message) {
	std::vector<std::string> values;
	for (std::size_t start = 0; start <= raw.size();) {
		const std::size_t end = std::min(raw.find(',', start), raw.size());
		std::string value = text::js_trim(std::string_view(raw).substr(start, end - start));
		if (!value.empty() && std::ranges::find(values, value) == values.end()) values.push_back(std::move(value));
		start = end + 1;
	}
	if (values.empty()) throw UsageError(empty_message);
	return values;
}

}
