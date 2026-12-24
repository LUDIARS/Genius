// Domain: distillation
#include "distill/card_output_schema.hpp"

#include "distill/output_check.hpp"

namespace gn::distill {
namespace {

const std::vector<std::string>& domains() {
	static const std::vector<std::string> values(domain::CARD_DOMAINS.begin(), domain::CARD_DOMAINS.end());
	return values;
}

const std::vector<std::string>& visibilities() {
	static const std::vector<std::string> values(domain::CARD_VISIBILITIES.begin(), domain::CARD_VISIBILITIES.end());
	return values;
}

//distilledCardSchema.extend({ category: categoryEnumSchema(names) })。key は shape の順に検査する (zod と同じ issue の順)
std::optional<domain::DistilledCard> card(OutputCheck& check, const json::Value* value, const IssuePath& path, const std::vector<std::string>& names) {
	const json::Value* object = check.object(value, path);
	if (object == nullptr) return std::nullopt;
	auto domain = check.one_of(object->find("domain"), child_path(path, "domain"), domains());
	auto visibility = check.one_of(object->find("visibility"), child_path(path, "visibility"), visibilities());
	auto category = check.one_of(object->find("category"), child_path(path, "category"), names);
	auto situation = check.text(object->find("situation"), child_path(path, "situation"), 1, domain::MAX_CARD_TEXT_LENGTH);
	auto judgment = check.text(object->find("judgment"), child_path(path, "judgment"), 1, domain::MAX_CARD_TEXT_LENGTH);
	auto rationale = check.text(object->find("rationale"), child_path(path, "rationale"), 1, domain::MAX_CARD_TEXT_LENGTH);
	//tags は省略なら [] (.default([]))。要素の検査に落ちても、数の上限の検査は zod と同じく続ける
	std::optional<std::vector<std::string>> tags = std::vector<std::string>{};
	if (const json::Value* raw_tags = object->find("tags"); raw_tags != nullptr) {
		const IssuePath tags_path = child_path(path, "tags");
		if (check.array(raw_tags, tags_path) == nullptr) {
			tags.reset();
		} else {
			const auto& items = raw_tags->as_array();
			for (std::size_t i = 0; i < items.size(); ++i) {
				auto tag = check.text(&items[i], child_path(tags_path, i), 1, domain::MAX_CARD_TAG_LENGTH);
				if (tag && tags) tags->push_back(std::move(*tag));
				else tags.reset();
			}
			if (items.size() > domain::MAX_CARD_TAG_COUNT) {
				check.add(tags_path, "too_big");
				tags.reset();
			}
		}
	}
	auto confidence = check.number(object->find("confidence"), child_path(path, "confidence"), 0, 1);
	if (!domain || !visibility || !category || !situation || !judgment || !rationale || !tags || !confidence) return std::nullopt;
	domain::DistilledCard out;
	out.domain = std::move(*domain);
	out.visibility = std::move(*visibility);
	out.category = std::move(*category);
	out.situation = std::move(*situation);
	out.judgment = std::move(*judgment);
	out.rationale = std::move(*rationale);
	out.tags = std::move(*tags);
	out.confidence = *confidence;
	return out;
}

}

std::vector<domain::DistilledCard> parse_card_batch(const json::Value& value, const std::vector<std::string>& category_names) {
	OutputCheck check;
	std::vector<domain::DistilledCard> cards;
	if (const json::Value* object = check.object(&value, {}); object != nullptr) {
		const IssuePath cards_path{ "cards" };
		if (const json::Value* items = check.array(object->find("cards"), cards_path); items != nullptr) {
			for (std::size_t i = 0; i < items->as_array().size(); ++i) {
				if (auto parsed = card(check, &items->as_array()[i], child_path(cards_path, i), category_names)) cards.push_back(std::move(*parsed));
			}
		}
	}
	check.throw_if_failed();
	return cards;
}

//z.discriminatedUnion("merge", ...)。merge が false / true のどちらでもなければ path ["merge"] の invalid_union だけ
MergeDecision parse_merge_decision(const json::Value& value, const std::vector<std::string>& category_names) {
	OutputCheck check;
	MergeDecision decision;
	if (const json::Value* object = check.object(&value, {}); object != nullptr) {
		const json::Value* merge = object->find("merge");
		if (merge == nullptr || !merge->is_bool()) {
			check.add({ "merge" }, "invalid_union");
		} else if (merge->as_bool()) {
			decision.merge = true;
			decision.card = card(check, object->find("card"), { "card" }, category_names);
		}
	}
	check.throw_if_failed();
	return decision;
}

}
