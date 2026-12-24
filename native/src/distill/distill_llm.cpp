// Domain: distillation
#include "distill/distill_llm.hpp"

namespace gn::distill {

std::string_view purpose_name(DistillPurpose purpose) {
	switch (purpose) {
	case DistillPurpose::cards: return "cards";
	case DistillPurpose::sensitive_check: return "sensitive-check";
	case DistillPurpose::merge_check: return "merge-check";
	case DistillPurpose::categorize: return "categorize";
	case DistillPurpose::contradiction_check: return "contradiction-check";
	case DistillPurpose::seat_classify: return "seat-classify";
	case DistillPurpose::quality_route: return "quality-route";
	case DistillPurpose::question_generation: return "question-generation";
	case DistillPurpose::answer_shaping: return "answer-shaping";
	case DistillPurpose::outcome_proposal: return "outcome-proposal";
	}
	return "cards";
}

}
