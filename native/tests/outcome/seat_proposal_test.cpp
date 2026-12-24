// Domain: judgment-outcome
//test/outcome/seat-proposal.test.ts の移植 (W4a は席の語彙と planSeatDecision だけ。SeatProposalService は席の
//repository を移す段で足す)
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#include "check.hpp"
#include "domain/seat.hpp"
#include "seats/seat_decision.hpp"
#include "seats/seat_label.hpp"

namespace {

gn::domain::SeatProposal proposal(std::string status = "proposed") {
	gn::domain::SeatProposal p;
	p.card_id = "c1";
	p.proposed_seat = "devops";
	p.confidence = 1;
	p.status = std::move(status);
	p.created_at = 1;
	return p;
}

gn::domain::SeatDecision confirm(std::optional<std::optional<std::string>> seat = std::nullopt) {
	return { "confirm", std::move(seat), "neco" };
}

}

GN_TEST("offers the 9 seats plus none to the classifier") {
	GN_CHECK_EQ(gn::domain::JUDGMENT_SEATS.size(), std::size_t{ 9 });
	std::vector<std::string> names;
	for (const auto& label : gn::seats::seat_classifier_labels()) names.push_back(label.name);
	std::vector<std::string> expected(gn::domain::JUDGMENT_SEATS.begin(), gn::domain::JUDGMENT_SEATS.end());
	expected.emplace_back("none");
	GN_CHECK(names == expected);
}

GN_TEST("maps none to no seat and refuses labels outside the vocabulary") {
	GN_CHECK(!gn::seats::to_proposed_seat("none"));
	GN_CHECK(gn::seats::to_proposed_seat("po") == std::optional<std::string>("po"));
	GN_CHECK_THROWS(gn::seats::to_proposed_seat("ceo"));
}

GN_TEST("confirms as proposed, with an override, or as no seat") {
	using gn::seats::SeatDecisionPlan;
	GN_CHECK(gn::seats::plan_seat_decision(proposal(), confirm()) == (SeatDecisionPlan{ "confirmed", "devops", "devops" }));
	GN_CHECK(gn::seats::plan_seat_decision(proposal(), confirm(std::optional<std::string>("pm")))->card_seat == std::optional<std::string>("pm"));
	const auto none = gn::seats::plan_seat_decision(proposal(), confirm(std::optional<std::string>()));
	GN_CHECK(none->status == "confirmed" && !none->card_seat);
}

GN_TEST("rejects without tagging and never overwrites a decided proposal") {
	using gn::seats::SeatDecisionPlan;
	GN_CHECK(gn::seats::plan_seat_decision(proposal(), { "reject", std::nullopt, "neco" }) == (SeatDecisionPlan{ "rejected", std::nullopt, std::nullopt }));
	GN_CHECK(!gn::seats::plan_seat_decision(proposal("confirmed"), { "reject", std::nullopt, "x" }));
}

//--- C++ 版で足したもの ---

GN_TEST("hands the classifier each seat's question and names the decided proposal in the refusal") {
	const auto labels = gn::seats::seat_classifier_labels();
	GN_CHECK(labels.front().description == std::optional<std::string>(std::string(gn::domain::JUDGMENT_SEAT_QUESTIONS.front().second)));
	GN_CHECK(labels.back().description.has_value());
	const auto refused = gn::seats::plan_seat_decision(proposal("rejected"), confirm());
	GN_CHECK(!refused && refused.error() == "proposal for c1 is already rejected");
}

GN_TEST_MAIN()
