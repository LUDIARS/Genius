// Domain: judgment-outcome
//genius seats <propose|list|confirm|reject> (src/commands/seat-commands.ts の移植、spec/feature/judgment-outcome.md §4・§6)
//  propose は categorize と同じく DB と判定の backend を直接使う。確定は人間の操作で、サーバの API を叩く
//@implements SPEC-GENIUS-SEAT-TAG
#include "api/dto.hpp"
#include "cards/pg_card_repository.hpp"
#include "classify/create_classifier.hpp"
#include "commands/cli_commands.hpp"
#include "commands/parse_args.hpp"
#include "domain/seat.hpp"
#include "pg/session.hpp"
#include "seats/seat_proposal_service.hpp"
#include "text/js_uri.hpp"

namespace gn::commands {
namespace {

using json::Value;

constexpr std::int64_t DEFAULT_PROPOSE_LIMIT = 100;

int run_propose(Args args, const CliContext& context) {
	const ParsedArgs parsed = parse_args(args, { { "limit" } }, false);
	const auto raw = parsed.value("limit");
	const std::int64_t limit = raw ? positive_integer(*raw, "--limit") : DEFAULT_PROPOSE_LIMIT;
	const auto pool = context.open_database();
	const auto llm = context.make_llm();
	llm->assert_ready();
	const auto classifier = classify::create_classifier(context.config, *llm);
	pg::Session session(*pool);
	cards::PgCardRepository cards(session, { .id_factory = {}, .clock = context.clock });
	seats::PgSeatRepository seats(session, context.clock);
	seats::SeatProposalService service({
		.seats = seats,
		.cards = cards,
		.classifier = classifier.get(),
		.stdout_sink = [&context](std::string_view line) { context.write_stdout(std::string(line)); },
	});
	const seats::GenerateSeatProposalsResult result = service.generate(limit);
	Value out = Value::object();
	out.set("scanned", static_cast<double>(result.scanned));
	out.set("proposed", static_cast<double>(result.proposed));
	out.set("failed", static_cast<double>(result.failed));
	out.set("coverage", api::to_json(service.coverage()));
	context.print(out);
	//全部の失敗は backend の側の故障 (categorize と同じ)
	return result.scanned > 0 && result.failed == result.scanned ? 1 : 0;
}

int run_list(Args args, const CliContext& context) {
	const ParsedArgs parsed = parse_args(args, { { "status" }, { "limit" }, { "offset" } }, false);
	QueryParameters query;
	if (const auto status = parsed.value("status")) query.emplace_back("status", choice(*status, "--status", domain::SEAT_PROPOSAL_STATUSES));
	if (const auto limit = parsed.value("limit")) query.emplace_back("limit", *limit);
	if (const auto offset = parsed.value("offset")) query.emplace_back("offset", *offset);
	context.print(request_json(context, "GET", "/api/clone/seat-proposals", nullptr, query));
	return 0;
}

int run_decision(Args args, const CliContext& context, const std::string& action) {
	const ParsedArgs parsed = parse_args(args, { { "seat" }, { "by" } }, true);
	if (parsed.positionals.size() != 1) throw UsageError("seats " + action + " requires exactly one <cardId>");
	const auto seat = parsed.value("seat");
	if (action == "reject" && seat) throw UsageError("seats reject does not accept --seat");
	Value body = Value::object();
	body.set("action", action);
	body.set("decidedBy", required_option(parsed.value("by"), "by"));
	//none は「どの席にも当たらない」として確定する
	if (seat) body.set("seat", *seat == domain::NO_SEAT_LABEL ? Value() : Value(choice(*seat, "--seat", domain::JUDGMENT_SEATS)));
	const std::string path = "/api/clone/seat-proposals/" + text::js_encode_uri_component(parsed.positionals[0]) + "/decision";
	context.print(request_json(context, "POST", path, &body));
	return 0;
}

}

int run_seats_command(Args args, const CliContext& context) {
	const std::string verb = args.empty() ? "" : args[0];
	const Args rest = args.empty() ? args : args.subspan(1);
	if (verb == "propose") return run_propose(rest, context);
	if (verb == "list") return run_list(rest, context);
	if (verb == "confirm" || verb == "reject") return run_decision(rest, context, verb);
	throw UsageError("seats requires one of: propose, list, confirm, reject");
}

}
