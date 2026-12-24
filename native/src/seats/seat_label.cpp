// Domain: judgment-outcome
#include "seats/seat_label.hpp"

#include <stdexcept>

#include "domain/seat.hpp"
#include "augur/contract_runtime.hpp" /* augur-inject:import:eb683ab1 */
#include "../contracts/seat_label.contract.hpp" /* augur-inject:contract-predicate:d84a0cb6 */

namespace gn::seats {

std::vector<classify::ChoiceLabel> seat_classifier_labels() {
	std::vector<classify::ChoiceLabel> labels;
	for (const auto& [seat, question] : domain::JUDGMENT_SEAT_QUESTIONS) labels.push_back({ std::string(seat), std::string(question) });
	labels.push_back({ std::string(domain::NO_SEAT_LABEL), "どの席の判断にも当たらない (個人の趣味・雑談・作業手順の記録など)" });
	return labels;
}

std::optional<std::string> to_proposed_seat(std::string_view label) { return ::augur::invoke_observed(::augur::ContractSpec{"C-5", "4aac7504", "src/seats/seat_label.cpp:17"}, contracts::to_proposed_seat_checks, [&]() -> std::optional<std::string> { /* augur-inject:contract-wrap:4aac7504 */
	if (label == domain::NO_SEAT_LABEL) return std::nullopt;
	for (const std::string_view seat : domain::JUDGMENT_SEATS) {
		if (label == seat) return std::string(seat);
	}
	throw std::runtime_error("Seat classifier returned a label outside the vocabulary");
}, label); /* augur-inject:contract-end:4aac7504 */ }

}
