// Domain: judgment-outcome
//W4a の判断の規則の Node 版との突き合わせ (native/tests/tools/judgment-compat.ts が書いた期待値と比べる)
//  返信の読み方・パスの伏せ方・切り詰め・「結果は?」の投稿文・Elegantia への写し・期間・アーカイブの閾値・一致率・席を、
//  同じ入力で JSON の綴りまで比べる
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>

#include "check.hpp"
#include "distill/distill_errors.hpp"
#include "elegantia/antipattern_payload.hpp"
#include "elegantia/quality_route_eligibility.hpp"
#include "feedback/archive_policy.hpp"
#include "ingest/failure_classification.hpp"
#include "json/parse.hpp"
#include "json/stringify.hpp"
#include "outcome/followup_message.hpp"
#include "outcome/followup_window.hpp"
#include "outcome/outcome_reply.hpp"
#include "outcome/outcome_stats.hpp"
#include "seats/seat_decision.hpp"
#include "seats/seat_label.hpp"

namespace {

using gn::json::Value;

Value expectations() {
	const char* path = std::getenv("GN_JUDGMENT_COMPAT_JSON");
	if (path == nullptr) throw gn::test::Failure("GN_JUDGMENT_COMPAT_JSON is not set");
	std::ifstream file(path, std::ios::binary);
	if (!file) throw gn::test::Failure(std::string("cannot open ") + path);
	std::ostringstream text;
	text << file.rdbuf();
	return gn::json::parse(text.str());
}

const Value& all() {
	static const Value value = expectations();
	return value;
}

const Value::Array& section(const char* name) { return all().find(name)->as_array(); }

const std::string& str(const Value& value, const char* key) { return value.find(key)->as_string(); }
std::int64_t integer(const Value& value, const char* key) { return static_cast<std::int64_t>(value.find(key)->as_number()); }

Value optional_string(const std::optional<std::string>& value) { return value ? Value(*value) : Value(); }
Value optional_integer(const std::optional<std::int64_t>& value) { return value ? Value(static_cast<double>(*value)) : Value(); }
std::optional<std::string> to_optional_string(const Value* value) { return value != nullptr && value->is_string() ? std::optional<std::string>(value->as_string()) : std::nullopt; }

//期待値から入力の key を抜いた残り (結果の部分) と、C++ 版の結果を綴りで比べる
void check_same(const Value& expected, const Value& actual, std::initializer_list<const char*> input_keys) {
	Value trimmed = Value::object();
	for (const auto& member : expected.members()) {
		bool input = false;
		for (const char* key : input_keys) input = input || member.key == key;
		if (!input) trimmed.set(member.key, member.value);
	}
	GN_CHECK_EQ(gn::json::stringify(actual, 2), gn::json::stringify(trimmed, 2));
}

gn::domain::CloneCard card(const std::string& judgment, const std::string& visibility) {
	gn::domain::CloneCard c;
	c.id = "01CARD";
	c.domain = "work";
	c.visibility = visibility;
	c.situation = "situation text";
	c.judgment = judgment;
	c.rationale = "rationale text";
	c.tags = { "t1", "t2" };
	c.confidence = 0.9;
	c.source_ref = "memory:private/notes.md#card-sha256-abc";
	c.created_at = 1;
	c.updated_at = 1;
	return c;
}

Value tally_json(Value object, const gn::outcome::OutcomeTally& tally) {
	object.set("total", static_cast<double>(tally.total));
	object.set("match", static_cast<double>(tally.match));
	object.set("mismatch", static_cast<double>(tally.mismatch));
	object.set("matchRate", tally.match_rate ? Value(*tally.match_rate) : Value());
	return object;
}

template <class Run>
Value attempt(Run run) {
	Value out = Value::object();
	try {
		out.set("result", run());
	} catch (const std::exception& error) {
		out = Value::object();
		out.set("error", error.what());
	}
	return out;
}

}

GN_TEST("reads outcome replies like Node") {
	for (const Value& entry : section("replies")) {
		const auto parsed = gn::outcome::parse_outcome_reply(str(entry, "text"), str(entry, "judgment"));
		Value actual = Value::object();
		actual.set("ok", parsed.has_value());
		if (parsed) {
			actual.set("verdict", parsed->verdict);
			actual.set("adoptedDecision", parsed->adopted_decision);
			actual.set("actualResult", parsed->actual_result);
		} else {
			actual.set("reason", parsed.error());
		}
		check_same(entry, actual, { "text", "judgment" });
	}
}

GN_TEST("redacts paths and truncates managed messages like Node") {
	for (const Value& entry : section("paths")) GN_CHECK_EQ(gn::ingest::redact_paths(str(entry, "text")), str(entry, "redacted"));
	for (const Value& entry : section("managed")) {
		const auto classified = gn::ingest::classify_ingest_error(std::make_exception_ptr(gn::distill::DistillationBackendError(str(entry, "text"))));
		GN_CHECK_EQ(classified.message, str(entry, "message"));
	}
}

GN_TEST("writes the follow-up post and the Elegantia payload like Node") {
	for (const Value& entry : section("followups")) {
		GN_CHECK_EQ(gn::outcome::format_outcome_followup_text(card(str(entry, "judgment"), str(entry, "visibility")), 14), str(entry, "text"));
	}
	for (const Value& entry : section("antipatterns")) {
		const auto payload = gn::elegantia::to_elegantia_antipattern(card(str(entry, "judgment"), "public"));
		GN_CHECK_EQ(gn::json::stringify(gn::elegantia::antipattern_payload_json(payload), 2), gn::json::stringify(*entry.find("payload"), 2));
	}
	for (const Value& entry : section("eligibility")) {
		const Value& overrides = *entry.find("overrides");
		auto c = card("j", "public");
		if (const Value* v = overrides.find("visibility")) c.visibility = v->as_string();
		if (const Value* v = overrides.find("supersededBy")) c.superseded_by = v->as_string();
		if (const Value* v = overrides.find("retiredAt")) c.retired_at = static_cast<std::int64_t>(v->as_number());
		if (const Value* v = overrides.find("discardedAt")) c.discarded_at = static_cast<std::int64_t>(v->as_number());
		GN_CHECK_EQ(gn::elegantia::quality_route_eligible(c), entry.find("eligible")->as_bool());
	}
}

GN_TEST("computes windows, archive decisions and outcome stats like Node") {
	for (const Value& entry : section("windows")) {
		const Value actual = attempt([&] {
			const auto window = gn::outcome::followup_due_window(integer(entry, "now"), integer(entry, "delay"), integer(entry, "window"));
			Value out = Value::object();
			out.set("decidedFrom", static_cast<double>(window.decided_from));
			out.set("decidedTo", static_cast<double>(window.decided_to));
			return out;
		});
		check_same(entry, actual, { "now", "delay", "window" });
	}
	for (const Value& entry : section("archive")) {
		const Value& s = *entry.find("summary");
		const gn::domain::CardFeedbackSummary summary{ integer(s, "great"), integer(s, "good"), integer(s, "poor"), integer(s, "notInCase") };
		const Value& t = *entry.find("thresholds");
		const Value actual = attempt([&] {
			return Value(t.is_null() ? gn::feedback::should_archive(summary)
				: gn::feedback::should_archive(summary, { integer(t, "minimumPoor"), t.find("poorRatio")->as_number() }));
		});
		check_same(entry, actual, { "summary", "thresholds" });
	}
	const std::vector<gn::outcome::OutcomeStatRow> rows = {
		{ "devops", "match", 3 }, { "devops", "mismatch", 1 }, { std::nullopt, "mismatch", 2 },
		{ "quality", "match", 1 }, { "pm", "mismatch", 2 }, { "devops", "match", 2 },
	};
	for (const Value& entry : section("stats")) {
		const Value& q = *entry.find("query");
		gn::outcome::OutcomeStatsQuery query{ to_optional_string(q.find("seat")), std::nullopt, std::nullopt };
		if (q.find("from")->is_number()) query.from = integer(q, "from");
		if (q.find("to")->is_number()) query.to = integer(q, "to");
		const Value actual = attempt([&] {
			const auto stats = gn::outcome::summarize_outcome_stats(rows, query);
			Value out = Value::object();
			out.set("seat", optional_string(stats.seat));
			out.set("from", optional_integer(stats.from));
			out.set("to", optional_integer(stats.to));
			out = tally_json(std::move(out), stats);
			Value::Array by_seat;
			for (const auto& seat : stats.by_seat) {
				Value item = Value::object();
				item.set("seat", optional_string(seat.seat));
				by_seat.push_back(tally_json(std::move(item), seat));
			}
			out.set("bySeat", Value(std::move(by_seat)));
			return out;
		});
		check_same(entry, actual, { "query" });
	}
}

GN_TEST("reads seat labels and plans seat decisions like Node") {
	for (const Value& entry : section("seats")) {
		const Value actual = attempt([&] { return optional_string(gn::seats::to_proposed_seat(str(entry, "label"))); });
		check_same(entry, actual, { "label" });
	}
	for (const Value& entry : section("decisions")) {
		const Value& p = *entry.find("proposal");
		const Value& d = *entry.find("decision");
		gn::domain::SeatProposal proposal;
		proposal.card_id = "c1";
		proposal.status = str(p, "status");
		proposal.proposed_seat = to_optional_string(p.find("proposedSeat"));
		gn::domain::SeatDecision decision{ str(d, "action"), std::nullopt, "neco" };
		if (const Value* seat = d.find("seat")) decision.seat = to_optional_string(seat);
		const auto plan = gn::seats::plan_seat_decision(proposal, decision);
		Value actual = Value::object();
		actual.set("ok", plan.has_value());
		if (plan) {
			actual.set("status", plan->status);
			actual.set("decidedSeat", optional_string(plan->decided_seat));
			actual.set("cardSeat", optional_string(plan->card_seat));
		} else {
			actual.set("reason", plan.error());
		}
		GN_CHECK_EQ(gn::json::stringify(actual, 2), gn::json::stringify(*entry.find("plan"), 2));
	}
}

GN_TEST_MAIN()
