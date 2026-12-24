// Domain: distillation
#include "classify/classifier.hpp"

namespace gn::classify {

std::string_view purpose_name(ClassifyPurpose purpose) {
	switch (purpose) {
	case ClassifyPurpose::categorize: return "categorize";
	case ClassifyPurpose::contradiction_check: return "contradiction-check";
	case ClassifyPurpose::seat_classify: return "seat-classify";
	case ClassifyPurpose::quality_route: return "quality-route";
	}
	return "categorize";
}

}
