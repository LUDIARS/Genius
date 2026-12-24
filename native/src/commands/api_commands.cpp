// Domain: cli-and-eval
//動いているサーバの HTTP API を叩くだけのコマンド: query・ingest・stats・feedback
#include <stdexcept>

#include "client/genius_http_client.hpp"
#include "commands/cli_commands.hpp"
#include "commands/parse_args.hpp"
#include "domain/card.hpp"
#include "domain/feedback.hpp"
#include "json/stringify.hpp"
#include "readers/source_reader.hpp"

namespace gn::commands {
namespace {

using json::Value;

constexpr std::int64_t MAX_QUERY_RESULTS = 100;

Value string_array(const std::vector<std::string>& values) {
	Value::Array out;
	for (const std::string& value : values) out.emplace_back(value);
	return Value(std::move(out));
}

std::string rating_list() {
	std::string out;
	for (const std::string_view rating : domain::CARD_FEEDBACK_RATINGS) out += (out.empty() ? "" : " | ") + std::string(rating);
	return out;
}

client::GeniusHttpClient client_for(const CliContext& context) { return client::GeniusHttpClient({ .base_url = context.base_url, .fetch = context.fetch }); }

}

int run_query_command(Args args, const CliContext& context) {
	const ParsedArgs parsed = parse_args(args, { { "domain" }, { "visibility" }, { "categories" }, { "k", true, "k" } }, true);
	if (parsed.positionals.size() != 1) throw UsageError("query requires exactly one text argument");
	const std::int64_t k = positive_integer(parsed.value("k").value_or("8"), "k", MAX_QUERY_RESULTS);
	Value input = Value::object();
	input.set("text", parsed.positionals[0]);
	if (const auto domain = parsed.value("domain")) input.set("domain", choice(*domain, "--domain", domain::CARD_DOMAINS));
	if (const auto visibility = parsed.value("visibility")) input.set("visibility", choice(*visibility, "--visibility", domain::CARD_VISIBILITIES));
	if (const auto categories = parsed.value("categories")) {
		input.set("categories", string_array(comma_list(*categories, "--categories must contain at least one category")));
	}
	input.set("k", static_cast<double>(k));
	context.print(client_for(context).query(input));
	return 0;
}

int run_ingest_command(Args args, const CliContext& context) {
	const ParsedArgs parsed = parse_args(args,
		{ { "sources" }, { "tier2", false }, { "budget-files" }, { "allow-missing", false }, { "retry-failed", false } }, false);
	const auto budget = parsed.value("budget-files");
	if (parsed.flag("retry-failed") && budget) throw UsageError("--retry-failed does not accept --budget-files");
	std::optional<std::int64_t> budget_files;
	if (budget) budget_files = positive_integer(*budget, "budget-files");
	Value body = Value::object();
	if (const auto raw = parsed.value("sources")) {
		std::vector<std::string> sources = comma_list(*raw, "--sources must contain at least one source");
		for (std::string& source : sources) source = choice(source, "--sources", readers::SOURCE_NAMES);
		body.set("sources", string_array(sources));
	}
	body.set("tier2", parsed.flag("tier2"));
	if (budget_files) body.set("budgetFiles", static_cast<double>(*budget_files));
	body.set("allowMissing", parsed.flag("allow-missing"));
	body.set("retryFailed", parsed.flag("retry-failed"));

	const Value response = request_json(context, "POST", "/api/clone/ingest/run", &body);
	const Value* id = response.find("id");
	const Value* status = response.find("status");
	if (id == nullptr || !id->is_string() || id->as_string().empty() || status == nullptr || *status != Value("running")) {
		throw std::runtime_error("Genius API returned an invalid ingest response");
	}
	Value started = Value::object();
	started.set("id", *id);
	started.set("status", *status);
	context.print(started);
	return 0;
}

int run_stats_command(Args args, const CliContext& context) {
	if (!args.empty()) throw UsageError("stats does not accept arguments");
	context.print(request_json(context, "GET", "/api/clone/stats"));
	return 0;
}

//カード評価の送信 (spec/feature/card-feedback.md §5)。loopback からの手作業用なので publicOnly は立てない (sensitive のカードにも付けられる)
int run_feedback_command(Args args, const CliContext& context) {
	const ParsedArgs parsed = parse_args(args, { { "note" }, { "source" }, { "query-id" } }, true);
	if (parsed.positionals.size() != 2) throw UsageError("feedback requires <cardId> and <rating> (" + rating_list() + ")");
	Value input = Value::object();
	input.set("cardId", parsed.positionals[0]);
	input.set("rating", choice(parsed.positionals[1], "rating", domain::CARD_FEEDBACK_RATINGS));
	if (const auto note = parsed.value("note")) input.set("note", *note);
	if (const auto source = parsed.value("source")) input.set("source", *source);
	if (const auto query_id = parsed.value("query-id")) input.set("queryId", *query_id);
	context.print(client_for(context).send_card_feedback(input));
	return 0;
}

}
