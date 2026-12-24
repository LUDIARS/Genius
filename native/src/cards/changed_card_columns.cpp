// Domain: cards-store
#include "cards/changed_card_columns.hpp"

namespace gn::cards {

std::vector<std::string> changed_card_columns(const domain::CloneCard& before, const domain::CloneCard& after) {
	std::vector<std::string> changed;
	if (before.domain != after.domain) changed.emplace_back("domain");
	if (before.visibility != after.visibility) changed.emplace_back("visibility");
	if (before.category != after.category) changed.emplace_back("category");
	if (before.situation != after.situation) changed.emplace_back("situation");
	if (before.judgment != after.judgment) changed.emplace_back("judgment");
	if (before.rationale != after.rationale) changed.emplace_back("rationale");
	if (before.tags != after.tags) changed.emplace_back("tags");
	if (before.confidence != after.confidence) changed.emplace_back("confidence");
	if (before.superseded_by != after.superseded_by) changed.emplace_back("superseded_by");
	if (before.retired_at != after.retired_at) changed.emplace_back("retired_at");
	return changed;
}

}
