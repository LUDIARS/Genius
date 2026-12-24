// Domain: judgment-outcome
#include "domain/outcome_proposal.hpp"

#include <algorithm>
#include <tuple>

namespace gn::domain {

std::vector<OutcomeEvidenceSummary> summarize_outcome_evidence(const std::vector<OutcomeEvidence>& evidence) {
	std::vector<OutcomeEvidenceSummary> summaries;
	for (const OutcomeEvidence& item : evidence) {
		const auto found = std::ranges::find(summaries, item.kind, &OutcomeEvidenceSummary::kind);
		if (found == summaries.end()) {
			summaries.push_back({ .kind = item.kind, .count = 1, .first_date = item.date, .last_date = item.date });
			continue;
		}
		found->count += 1;
		found->first_date = std::min(found->first_date, item.date);
		found->last_date = std::max(found->last_date, item.date);
	}
	std::ranges::sort(summaries, [](const OutcomeEvidenceSummary& a, const OutcomeEvidenceSummary& b) {
		return std::tie(a.first_date, a.kind) < std::tie(b.first_date, b.kind);
	});
	return summaries;
}

}
