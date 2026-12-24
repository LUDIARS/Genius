// Domain: active-questioning
#include "questions/generated_question_schema.hpp"

#include "distill/output_check.hpp"

namespace gn::questions {
namespace {

using distill::child_path;
using distill::IssuePath;
using distill::OutputCheck;

template <std::size_t N>
std::vector<std::string> options_of(const std::array<std::string_view, N>& values) {
	return std::vector<std::string>(values.begin(), values.end());
}

}

GeneratedQuestion parse_generated_question_output(const json::Value& value) {
	OutputCheck check;
	GeneratedQuestion out;
	const json::Value* object = check.object(&value, {});
	if (object != nullptr) {
		auto question = check.text(object->find("question"), { "question" }, 1, MAX_QUESTION_TEXT_LENGTH);
		auto context = check.text(object->find("context"), { "context" }, 1, MAX_QUESTION_TEXT_LENGTH);
		auto category = check.text(object->find("category"), { "category" }, 1, 128);
		auto question_domain = check.one_of(object->find("domain"), { "domain" }, options_of(domain::CARD_DOMAINS));
		auto visibility = check.one_of(object->find("visibility"), { "visibility" }, options_of(domain::CARD_VISIBILITIES));
		auto gap_kind = check.one_of(object->find("gapKind"), { "gapKind" }, options_of(GAP_KINDS));
		const IssuePath targets_path{ "targets" };
		if (const json::Value* targets = check.array(object->find("targets"), targets_path); targets != nullptr) {
			const auto& items = targets->as_array();
			for (std::size_t i = 0; i < items.size(); ++i) {
				const IssuePath item_path = child_path(targets_path, i);
				const json::Value* target = check.object(&items[i], item_path);
				if (target == nullptr) continue;
				auto kind = check.one_of(target->find("kind"), child_path(item_path, "kind"), options_of(QUESTION_TARGET_KINDS));
				auto id = check.text(target->find("id"), child_path(item_path, "id"), 1, MAX_QUESTION_TARGET_ID_LENGTH);
				check.reject_unknown_keys(*target, item_path, { "kind", "id" });
				if (kind && id) out.targets.push_back({ std::move(*kind), std::move(*id) });
			}
			if (items.empty()) check.add(targets_path, "too_small");
		}
		check.reject_unknown_keys(*object, {}, { "question", "context", "category", "domain", "visibility", "gapKind", "targets" });
		if (question) out.question = std::move(*question);
		if (context) out.context = std::move(*context);
		if (category) out.category = std::move(*category);
		if (question_domain) out.domain = std::move(*question_domain);
		if (visibility) out.visibility = std::move(*visibility);
		if (gap_kind) out.gap_kind = std::move(*gap_kind);
	}
	check.throw_if_failed();
	return out;
}

}
