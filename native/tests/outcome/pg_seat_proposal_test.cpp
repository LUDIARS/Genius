// Domain: judgment-outcome
//test/outcome/seat-proposal.test.ts の SeatProposalService の移植 (PostgreSQL 版、W4b-1)。ケース名は TS の it('…') と同じ
//  席の語彙と planSeatDecision は seat_proposal_test.cpp
#include <deque>
#include <string>
#include <vector>

#include "cards/card_discarded_error.hpp"
#include "cards/card_not_found_error.hpp"
#include "cards/pg_card_repository.hpp"
#include "check.hpp"
#include "pg_migrated_session.hpp"
#include "seats/pg_seat_repository.hpp"
#include "seats/seat_decision_conflict_error.hpp"
#include "seats/seat_proposal_service.hpp"

using gn::classify::ChoiceJudgment;
using gn::classify::ChoiceRequest;
using gn::classify::Disclosure;
using gn::domain::SeatDecision;
using gn::seats::GenerateSeatProposalsResult;

namespace {

int ref_seq = 0;

gn::domain::CreateCardInput input() {
	gn::domain::CreateCardInput in;
	in.domain = "work";
	in.visibility = "public";
	in.situation = "Choosing how to roll back a failed deploy";
	in.judgment = "Roll back first, investigate later";
	in.rationale = "Recovery time matters more than root cause";
	in.confidence = 0.8;
	in.source_ref = "memory:fixture.md#seat-" + std::to_string(++ref_seq);
	in.source_tier = 1;
	return in;
}

//判定の backend の代わり: 渡された要求を覚え、ラベルを順に返す。尽きたら backend が落ちたことにする
class FakeClassifier : public gn::classify::Classifier {
public:
	std::vector<ChoiceRequest> requests;
	std::deque<std::string> labels;

	gn::classify::NoulJudgment noul(const gn::classify::NoulRequest&) override { throw std::runtime_error("unused"); }
	ChoiceJudgment choice(const ChoiceRequest& request) override {
		requests.push_back(request);
		if (labels.empty()) throw gn::classify::ClassificationError("backend down");
		ChoiceJudgment judgment{ labels.front(), 0.7 };
		labels.pop_front();
		return judgment;
	}
};

SeatDecision confirm(const std::string& by = "neco") { return SeatDecision{ .action = "confirm", .seat = std::nullopt, .decided_by = by }; }
SeatDecision reject(const std::string& by = "neco") { return SeatDecision{ .action = "reject", .seat = std::nullopt, .decided_by = by }; }

struct Fixture : gn::test::PgMigratedSession {
	int id = 0;
	std::int64_t now = 1'000;
	gn::cards::PgCardRepository cards{ session, { [this] { return "card-" + std::to_string(++id); }, [this] { return ++now; } } };
	gn::seats::PgSeatRepository seats{ session, [this] { return ++now; } };
	FakeClassifier classifier;
	std::vector<std::string> lines;

	gn::seats::SeatProposalService service(bool with_classifier = true) {
		return gn::seats::SeatProposalService({ .seats = seats, .cards = cards, .classifier = with_classifier ? &classifier : nullptr,
			.stdout_sink = [this](std::string_view line) { lines.emplace_back(line); } });
	}
};

}

GN_TEST("proposes once per active card, keeps sensitive text local and isolates failures") {
	Fixture f;
	const auto pub = f.cards.create(input());
	auto sensitive_input = input();
	sensitive_input.visibility = "sensitive";
	const auto sensitive = f.cards.create(sensitive_input);
	const auto failing = f.cards.create(input());
	const auto retired = f.cards.create(input());
	gn::domain::CardPatch patch;
	patch.retired = true;
	f.cards.update(retired.id, patch);
	f.classifier.labels = { "devops", "none" };

	GN_CHECK(f.service().generate(10) == (GenerateSeatProposalsResult{ 3, 2, 1 }));
	std::vector<Disclosure> disclosures;
	for (const auto& request : f.classifier.requests) disclosures.push_back(request.disclosure);
	GN_CHECK(disclosures == (std::vector<Disclosure>{ Disclosure::public_, Disclosure::local_only, Disclosure::public_ }));
	GN_CHECK(f.classifier.requests[0].purpose == gn::classify::ClassifyPurpose::seat_classify);
	const auto pub_proposal = f.seats.get_proposal(pub.id);
	GN_CHECK(pub_proposal->proposed_seat == std::optional<std::string>("devops"));
	GN_CHECK_EQ(pub_proposal->confidence, 0.7);
	GN_CHECK(f.seats.get_proposal(sensitive.id).has_value());
	GN_CHECK(!f.seats.get_proposal(sensitive.id)->proposed_seat.has_value());
	GN_CHECK(!f.seats.get_proposal(failing.id).has_value());
	GN_CHECK(!f.seats.get_seat(pub.id).has_value());
	//進み具合の行はカードの id と席と失敗の種類だけ (本文や例外の文面は出さない)
	GN_CHECK(f.lines == (std::vector<std::string>{ "[seats] 1/3 card-1 -> devops\n", "[seats] 2/3 card-2 -> none\n",
							  "[seats] 3/3 card-3 failed (ClassificationError); skipping\n" }));

	f.classifier.labels = { "quality" };
	GN_CHECK(f.service().generate(10) == (GenerateSeatProposalsResult{ 1, 1, 0 }));
}

GN_TEST("tags the card only when a human confirms and reports coverage") {
	Fixture f;
	const auto card = f.cards.create(input());
	const auto other = f.cards.create(input());
	f.classifier.labels = { "devops", "none" };
	f.service().generate(10);

	const auto confirmed = f.service().decide(card.id, confirm());
	f.service().decide(other.id, confirm());

	GN_CHECK_EQ(confirmed.status, std::string("confirmed"));
	GN_CHECK(confirmed.decided_seat == std::optional<std::string>("devops"));
	GN_CHECK(confirmed.decided_by == std::optional<std::string>("neco"));
	const auto seat = f.seats.get_seat(card.id);
	GN_CHECK_EQ(seat->seat, std::string("devops"));
	GN_CHECK_EQ(seat->confirmed_by, std::string("neco"));
	GN_CHECK(f.service().seats_of({ card.id, other.id }) == (std::map<std::string, std::string>{ { card.id, "devops" } }));
	GN_CHECK(f.service().coverage() == (gn::seats::SeatCoverage{ 2, 1, 1, 0 }));
	GN_CHECK_THROWS_WITH(f.service().decide(card.id, reject()), gn::seats::SeatDecisionConflictError, "");
}

GN_TEST("needs a classifier to generate and a proposal to decide") {
	Fixture f;
	const auto card = f.cards.create(input());
	GN_CHECK_THROWS_WITH(f.service(false).generate(1), std::logic_error, "classifier");
	GN_CHECK_THROWS_WITH(f.service().decide(card.id, confirm()), gn::seats::SeatDecisionConflictError, "No seat proposal for " + card.id);
	GN_CHECK(f.service().list(std::string("proposed"), 10, 0).empty());
}

//--- C++ 版で足したケース ---

GN_TEST("confirms with an overriding seat, rejects without tagging, and lists by status") {
	Fixture f;
	const auto overridden = f.cards.create(input());
	const auto rejected = f.cards.create(input());
	const auto pending = f.cards.create(input());
	f.classifier.labels = { "devops", "pm", "ad" };
	f.service().generate(10);

	auto decision = confirm();
	decision.seat = std::optional<std::string>("architecture");
	f.service().decide(overridden.id, decision);
	const auto after_reject = f.service().decide(rejected.id, reject());

	GN_CHECK_EQ(f.seats.get_seat(overridden.id)->seat, std::string("architecture"));
	GN_CHECK_EQ(after_reject.status, std::string("rejected"));
	GN_CHECK(!f.seats.get_seat(rejected.id).has_value());
	//却下したカードは次の提案の対象に戻らない
	GN_CHECK(f.seats.list_unclassified(10).empty());

	const auto proposed = f.service().list(std::string("proposed"), 10, 0);
	GN_CHECK_EQ(proposed.size(), std::size_t{ 1 });
	GN_CHECK_EQ(proposed[0].card_id, pending.id);
	const auto all = f.service().list(std::nullopt, 10, 0);
	GN_CHECK_EQ(all.size(), std::size_t{ 3 });
	GN_CHECK_EQ(all[0].card_id, overridden.id);
	GN_CHECK_EQ(f.service().list(std::nullopt, 10, 2).size(), std::size_t{ 1 });
	GN_CHECK(f.service().coverage() == (gn::seats::SeatCoverage{ 3, 1, 0, 1 }));
}

GN_TEST("refuses decisions on unknown or discarded cards") {
	Fixture f;
	const auto card = f.cards.create(input());
	f.classifier.labels = { "devops" };
	f.service().generate(10);
	f.session.execute("UPDATE clone_cards SET discarded_at = 9000, discard_reason = 'ended-session' WHERE id = $1", { card.id });

	GN_CHECK_THROWS_WITH(f.service().decide("missing", confirm()), gn::cards::CardNotFoundError, "missing");
	GN_CHECK_THROWS_WITH(f.service().decide(card.id, confirm()), gn::cards::CardDiscardedError, card.id);
	GN_CHECK_EQ(f.seats.get_proposal(card.id)->status, std::string("proposed"));
}

GN_TEST("does not overwrite an existing proposal and rolls back a stale decision") {
	Fixture f;
	const auto card = f.cards.create(input());
	GN_CHECK(f.seats.insert_proposal(card.id, std::string("devops"), 0.5));
	GN_CHECK(!f.seats.insert_proposal(card.id, std::string("pm"), 0.9));
	GN_CHECK(f.seats.get_proposal(card.id)->proposed_seat == std::optional<std::string>("devops"));

	f.seats.apply_decision(card.id, "confirmed", std::string("devops"), std::string("devops"), "neco");
	GN_CHECK_THROWS_WITH(f.seats.apply_decision(card.id, "confirmed", std::string("pm"), std::string("pm"), "other"), std::runtime_error,
		"is no longer pending");
	GN_CHECK_EQ(f.seats.get_seat(card.id)->seat, std::string("devops"));
	GN_CHECK_THROWS_WITH(f.seats.list_unclassified(0), std::out_of_range, "seat proposal limit must be a positive integer");
}

GN_TEST_MAIN()
