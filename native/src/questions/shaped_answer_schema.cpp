// Domain: active-questioning
#include "questions/shaped_answer_schema.hpp"

#include "distill/output_check.hpp"
#include "domain/card.hpp"

namespace gn::questions {

ShapedAnswer parse_shaped_answer(const json::Value& value) {
	distill::OutputCheck check;
	ShapedAnswer out;
	if (const json::Value* object = check.object(&value, {}); object != nullptr) {
		auto situation = check.text(object->find("situation"), { "situation" }, 1, domain::MAX_CARD_TEXT_LENGTH);
		auto judgment = check.text(object->find("judgment"), { "judgment" }, 1, domain::MAX_CARD_TEXT_LENGTH);
		auto rationale = check.text(object->find("rationale"), { "rationale" }, 1, domain::MAX_CARD_TEXT_LENGTH);
		if (const json::Value* raw_tags = object->find("tags"); raw_tags != nullptr) {
			const distill::IssuePath tags_path{ "tags" };
			if (check.array(raw_tags, tags_path) != nullptr) {
				const auto& items = raw_tags->as_array();
				for (std::size_t i = 0; i < items.size(); ++i) {
					if (auto tag = check.text(&items[i], distill::child_path(tags_path, i), 1, domain::MAX_CARD_TAG_LENGTH)) out.tags.push_back(std::move(*tag));
				}
				if (items.size() > domain::MAX_CARD_TAG_COUNT) check.add(tags_path, "too_big");
			}
		}
		check.reject_unknown_keys(*object, {}, { "situation", "judgment", "rationale", "tags" });
		if (situation) out.situation = std::move(*situation);
		if (judgment) out.judgment = std::move(*judgment);
		if (rationale) out.rationale = std::move(*rationale);
	}
	check.throw_if_failed();
	return out;
}

}
