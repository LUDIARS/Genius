// Domain: cards-store
#include "cards/card_rules.hpp"

#include <stdexcept>
#include <unordered_set>
#include <utility>

#include "domain/card_schema.hpp"
#include "text/js_string.hpp"

namespace gn::cards {
namespace {

using domain::CloneCard;

//作るときの入力を整える。decided_by / discard_reason は必ず確定させる (省略 = null)
struct NormalizedCreate {
	domain::DistilledCard card;
	std::string source_ref;
	int source_tier = 1;
	std::optional<std::string> decided_by;
	std::optional<std::string> discard_reason;
};

NormalizedCreate normalize_create_input(const domain::DistilledCard& distilled, const std::string& source_ref, int source_tier,
	const std::optional<std::string>& decided_by, const std::optional<std::string>& discard_reason) {
	NormalizedCreate out;
	out.card = domain::parse_distilled_card(distilled);
	out.source_ref = text::js_trim(source_ref);
	if (out.source_ref.empty()) throw std::invalid_argument("sourceRef must not be empty");
	if (source_tier != 1 && source_tier != 2) throw std::invalid_argument("sourceTier must be 1 or 2");
	out.source_tier = source_tier;
	if (decided_by) out.decided_by = domain::parse_decision_author(*decided_by);
	if (discard_reason) out.discard_reason = domain::parse_discard_reason(*discard_reason);
	return out;
}

//null = active。それ以外は使える epoch ms (正の安全な整数)
void assert_retired_at(const std::optional<std::int64_t>& retired_at) {
	if (retired_at && (*retired_at <= 0 || *retired_at > MAX_SAFE_INTEGER)) {
		throw std::invalid_argument("card retiredAt must be a positive epoch-millisecond integer or null");
	}
}

//discard の 2 列は揃って付くか、どちらも付かない (migration 013 の CHECK)
void assert_discard_pair(const std::optional<std::int64_t>& discarded_at, const std::optional<std::string>& reason) {
	if (discarded_at.has_value() != reason.has_value()) {
		throw std::invalid_argument("card discardedAt and discardReason must be set together");
	}
	if (discarded_at && (*discarded_at <= 0 || *discarded_at > MAX_SAFE_INTEGER)) {
		throw std::invalid_argument("card discardedAt must be a positive epoch-millisecond integer or null");
	}
}

std::string non_empty_trimmed(const std::string& value, const char* name) {
	std::string trimmed = text::js_trim(value);
	if (trimmed.empty()) throw std::invalid_argument(std::string(name) + " must not be empty");
	return trimmed;
}

}

void assert_pagination_integer(std::int64_t value, const char* name, std::int64_t minimum) {
	if (value < minimum || value > MAX_SAFE_INTEGER) {
		throw std::invalid_argument(std::string(name) + " must be an integer >= " + std::to_string(minimum));
	}
}

std::string build_order_by(const std::string& sort, const std::string& order, const std::string& id_suffix) {
	std::string column;
	if (sort == "createdAt") column = "created_at";
	else if (sort == "confidence") column = "confidence";
	else throw std::invalid_argument("Unsupported card sort field: " + sort);
	if (order != "asc" && order != "desc") throw std::invalid_argument("Unsupported card sort order: " + order);
	const std::string direction = order == "asc" ? "ASC" : "DESC";
	return column + " " + direction + ", id" + id_suffix + " " + direction;
}

CheckedListFilters check_list_filters(const CardListFilters& filters) {
	assert_pagination_integer(filters.limit, "limit", 1);
	assert_pagination_integer(filters.offset, "offset", 0);
	CheckedListFilters out;
	if (filters.domain) out.domain = domain::parse_domain(*filters.domain);
	if (filters.visibility) out.visibility = domain::parse_visibility(*filters.visibility);
	if (filters.category) out.category = non_empty_trimmed(*filters.category, "category");
	if (filters.tag) out.tag = non_empty_trimmed(*filters.tag, "tag");
	if (filters.query) out.query = non_empty_trimmed(*filters.query, "query");
	return out;
}

CloneCard build_new_card(const domain::CreateCardInput& input, const ids::IdFactory& id_factory, const clock::Clock& clock) {
	const NormalizedCreate normalized = normalize_create_input(input, input.source_ref, input.source_tier, input.decided_by, input.discard_reason);
	const std::int64_t timestamp = clock();
	CloneCard card;
	static_cast<domain::DistilledCard&>(card) = normalized.card;
	card.id = id_factory();
	card.source_ref = normalized.source_ref;
	card.source_tier = normalized.source_tier;
	card.decided_by = normalized.decided_by;
	card.discard_reason = normalized.discard_reason;
	if (normalized.discard_reason) card.discarded_at = timestamp;
	card.created_at = timestamp;
	card.updated_at = timestamp;
	return card;
}

CloneCard check_clone_card(const CloneCard& card) {
	const NormalizedCreate normalized = normalize_create_input(card, card.source_ref, card.source_tier, card.decided_by, card.discard_reason);
	if (text::js_trim(card.id).empty()) throw std::invalid_argument("card id must not be empty");
	if (card.created_at < -MAX_SAFE_INTEGER || card.created_at > MAX_SAFE_INTEGER || card.updated_at < -MAX_SAFE_INTEGER ||
		card.updated_at > MAX_SAFE_INTEGER) {
		throw std::invalid_argument("card timestamps must be epoch-millisecond integers");
	}
	if (card.superseded_by && *card.superseded_by == card.id) throw std::invalid_argument("a card cannot supersede itself");
	assert_retired_at(card.retired_at);
	assert_discard_pair(card.discarded_at, normalized.discard_reason);
	CloneCard out;
	static_cast<domain::DistilledCard&>(out) = normalized.card;
	out.id = card.id;
	out.source_ref = normalized.source_ref;
	out.source_tier = normalized.source_tier;
	out.decided_by = normalized.decided_by;
	out.superseded_by = card.superseded_by;
	out.retired_at = card.retired_at;
	out.discarded_at = card.discarded_at;
	out.discard_reason = normalized.discard_reason;
	out.created_at = card.created_at;
	out.updated_at = card.updated_at;
	return out;
}

CloneCard apply_card_patch(const CloneCard& card, const domain::CardPatch& patch, const SupersededByLookup& lookup, const clock::Clock& clock) {
	domain::DistilledCard merged;
	merged.domain = patch.domain ? domain::parse_domain(*patch.domain) : card.domain;
	merged.visibility = patch.visibility ? domain::parse_visibility(*patch.visibility) : card.visibility;
	merged.category = patch.category ? *patch.category : card.category;
	merged.situation = patch.situation.value_or(card.situation);
	merged.judgment = patch.judgment.value_or(card.judgment);
	merged.rationale = patch.rationale.value_or(card.rationale);
	merged.tags = patch.tags.value_or(card.tags);
	merged.confidence = patch.confidence.value_or(card.confidence);
	const domain::DistilledCard distilled = domain::parse_distilled_card(merged);

	const std::optional<std::string> superseded_by = patch.superseded_by ? *patch.superseded_by : card.superseded_by;
	if (superseded_by && *superseded_by == card.id) throw std::invalid_argument("a card cannot supersede itself");
	assert_supersede_chain(card.id, superseded_by, lookup);

	CloneCard out = card;
	static_cast<domain::DistilledCard&>(out) = distilled;
	out.superseded_by = superseded_by;
	out.retired_at = next_retired_at(card, patch.retired, clock);
	out.updated_at = clock();
	return out;
}

std::optional<std::int64_t> next_retired_at(const CloneCard& card, std::optional<bool> retired, const clock::Clock& clock) {
	if (!retired) return card.retired_at;
	if (!*retired) return std::nullopt;
	return card.retired_at ? card.retired_at : std::optional<std::int64_t>(clock());
}

void assert_supersede_chain(const std::string& card_id, const std::optional<std::string>& replacement_id, const SupersededByLookup& lookup) {
	std::optional<std::string> next = replacement_id;
	std::unordered_set<std::string> visited;
	while (next) {
		if (*next == card_id) throw std::invalid_argument("supersededBy would create a cycle for card " + card_id);
		if (visited.contains(*next)) throw std::invalid_argument("supersededBy chain already contains a cycle at card " + *next);
		visited.insert(*next);
		const auto replacement = lookup(*next);
		if (!replacement) throw std::invalid_argument("Superseding card not found: " + *next);
		next = *replacement;
	}
}

}
