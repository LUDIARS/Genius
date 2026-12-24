// Domain: judgment-outcome
//genius outcome … (src/commands/outcome-commands.ts の移植、spec/feature/judgment-outcome.md §6・outcome-lifelog.md §6)
//@implements SPEC-GENIUS-OUTCOME-FOLLOWUP
//@implements SPEC-GENIUS-OUTCOME-LIFELOG
#include "api/dto.hpp"
#include "commands/cli_commands.hpp"
#include "commands/parse_args.hpp"
#include "domain/outcome.hpp"
#include "domain/outcome_proposal.hpp"
#include "domain/seat.hpp"
#include "outcome/lifelog/create_outcome_proposer.hpp"
#include "outcome/lifelog/outcome_proposer.hpp"
#include "outcome/outcome_followup_relay.hpp"
#include "runtime/followup_relay_wiring.hpp"
#include "text/js_uri.hpp"

namespace gn::commands {
namespace {

using json::Value;

std::string card_outcome_path(const std::string& card_id) { return "/api/clone/cards/" + text::js_encode_uri_component(card_id) + "/outcome"; }

int run_set(Args args, const CliContext& context) {
	const ParsedArgs parsed = parse_args(args, { { "verdict" }, { "adopted" }, { "result" }, { "by" } }, true);
	if (parsed.positionals.size() != 1) throw UsageError("outcome set requires exactly one <cardId>");
	Value body = Value::object();
	body.set("verdict", choice(required_option(parsed.value("verdict"), "verdict"), "--verdict", domain::OUTCOME_VERDICTS));
	body.set("adoptedDecision", required_option(parsed.value("adopted"), "adopted"));
	body.set("actualResult", required_option(parsed.value("result"), "result"));
	body.set("recordedBy", required_option(parsed.value("by"), "by"));
	body.set("via", "cli");
	context.print(request_json(context, "PUT", card_outcome_path(parsed.positionals[0]), &body));
	return 0;
}

int run_get(Args args, const CliContext& context) {
	if (args.size() != 1) throw UsageError("outcome get requires exactly one <cardId>");
	context.print(request_json(context, "GET", card_outcome_path(args[0])));
	return 0;
}

int run_stats(Args args, const CliContext& context) {
	const ParsedArgs parsed = parse_args(args, { { "seat" }, { "from" }, { "to" } }, false);
	QueryParameters query;
	if (const auto seat = parsed.value("seat")) query.emplace_back("seat", choice(*seat, "--seat", domain::JUDGMENT_SEATS));
	if (const auto from = parsed.value("from")) query.emplace_back("from", *from);
	if (const auto to = parsed.value("to")) query.emplace_back("to", *to);
	context.print(request_json(context, "GET", "/api/clone/stats/outcome", nullptr, query));
	return 0;
}

//ingest を待たずに手で 1 回回す。無効なら理由の 1 行 (標準出力) と 1: 「何もしなかった」を成功にしない
int run_followup(Args args, const CliContext& context) {
	if (!args.empty()) throw UsageError("outcome followup does not accept arguments");
	const auto pool = context.open_database();
	const auto relay = runtime::create_wired_followup_relay(context.config, *pool, context.fetch, context.clock,
		[&context](const std::string& message) { context.write_stdout(message + "\n"); });
	if (relay == nullptr) return 1;
	const outcome::OutcomeFollowupRelayResult result = relay->run();
	Value out = Value::object();
	out.set("asked", static_cast<double>(result.asked));
	out.set("recorded", static_cast<double>(result.recorded));
	context.print(out);
	return 0;
}

//行動ログから案を作る。--card は 1 枚 (窓は見ない)、無ければ「結果は?」と同じ窓のカードを --limit 枚まで
int run_propose(Args args, const CliContext& context) {
	const ParsedArgs parsed = parse_args(args, { { "card" }, { "limit" } }, false);
	const auto card_id = parsed.value("card");
	const auto raw_limit = parsed.value("limit");
	if (card_id && raw_limit) throw UsageError("outcome propose does not accept --card with --limit");
	std::optional<std::int64_t> limit;
	if (raw_limit) limit = positive_integer(*raw_limit, "--limit");
	const auto pool = context.open_database();
	const auto proposer = outcome::create_outcome_proposer(context.config, *pool, {
		.fetch = context.fetch,
		.clock = context.clock,
		.warning_sink = [&context](const std::string& message) { context.write_stdout(message + "\n"); },
	});
	if (proposer == nullptr) return 1;
	Value out = Value::object();
	if (card_id) {
		const auto proposal = proposer->propose(required_option(card_id, "card"));
		out.set("proposal", proposal ? api::to_json(*proposal) : Value());
		context.print(out);
		return 0;
	}
	const outcome::OutcomeProposerCounts counts = proposer->run(limit);
	out.set("proposed", static_cast<double>(counts.proposed));
	out.set("unknown", static_cast<double>(counts.unknown));
	out.set("failed", static_cast<double>(counts.failed));
	context.print(out);
	return counts.failed > 0 && counts.proposed == 0 && counts.unknown == 0 ? 1 : 0;
}

int run_proposals(Args args, const CliContext& context) {
	const ParsedArgs parsed = parse_args(args, { { "status" }, { "limit" }, { "offset" } }, false);
	QueryParameters query;
	if (const auto status = parsed.value("status")) query.emplace_back("status", choice(*status, "--status", domain::OUTCOME_PROPOSAL_STATUSES));
	if (const auto limit = parsed.value("limit")) query.emplace_back("limit", *limit);
	if (const auto offset = parsed.value("offset")) query.emplace_back("offset", *offset);
	context.print(request_json(context, "GET", "/api/clone/outcome-proposals", nullptr, query));
	return 0;
}

//案の確定 (confirm)・直して確定 (correct)・却下 (reject)。直す中身を取るのは correct だけ
int run_decision(Args args, const CliContext& context, const std::string& action) {
	const ParsedArgs parsed = action == "correct" ? parse_args(args, { { "by" }, { "verdict" }, { "adopted" }, { "result" } }, true)
												  : parse_args(args, { { "by" } }, true);
	if (parsed.positionals.size() != 1) throw UsageError("outcome " + action + " requires exactly one <cardId>");
	Value body = Value::object();
	body.set("action", action);
	body.set("by", required_option(parsed.value("by"), "by"));
	body.set("via", "cli");
	if (action == "correct") {
		body.set("verdict", choice(required_option(parsed.value("verdict"), "verdict"), "--verdict", domain::OUTCOME_VERDICTS));
		body.set("adoptedDecision", required_option(parsed.value("adopted"), "adopted"));
		body.set("actualResult", required_option(parsed.value("result"), "result"));
	}
	const std::string path = "/api/clone/outcome-proposals/" + text::js_encode_uri_component(parsed.positionals[0]) + "/decision";
	context.print(request_json(context, "POST", path, &body));
	return 0;
}

}

int run_outcome_command(Args args, const CliContext& context) {
	const std::string verb = args.empty() ? "" : args[0];
	const Args rest = args.empty() ? args : args.subspan(1);
	if (verb == "set") return run_set(rest, context);
	if (verb == "get") return run_get(rest, context);
	if (verb == "stats") return run_stats(rest, context);
	if (verb == "followup") return run_followup(rest, context);
	if (verb == "propose") return run_propose(rest, context);
	if (verb == "proposals") return run_proposals(rest, context);
	if (verb == "confirm" || verb == "correct" || verb == "reject") return run_decision(rest, context, verb);
	throw UsageError("outcome requires one of: set, get, stats, followup, propose, proposals, confirm, correct, reject");
}

}
