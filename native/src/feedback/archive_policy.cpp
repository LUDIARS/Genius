// Domain: cards-store
//@implements SPEC-GENIUS-CARD-FEEDBACK-ARCHIVE
#include "feedback/archive_policy.hpp"

#include <cmath>
#include <stdexcept>

namespace gn::feedback {
namespace {

constexpr std::int64_t MAX_SAFE_INTEGER = 9'007'199'254'740'991;

}

void assert_archive_thresholds(const ArchiveThresholds& thresholds) {
	if (thresholds.minimum_poor < 1 || thresholds.minimum_poor > MAX_SAFE_INTEGER) {
		throw std::invalid_argument("feedback.minimumPoor must be an integer >= 1");
	}
	if (!std::isfinite(thresholds.poor_ratio) || thresholds.poor_ratio <= 0 || thresholds.poor_ratio > 1) {
		throw std::invalid_argument("feedback.poorRatio must be a number in (0, 1]");
	}
}

bool should_archive(const domain::CardFeedbackSummary& summary, const ArchiveThresholds& thresholds) {
	assert_archive_thresholds(thresholds);
	if (summary.poor < thresholds.minimum_poor) return false;
	const std::int64_t judged = domain::judged_feedback_count(summary);
	if (judged == 0) return false;
	return static_cast<double>(summary.poor) / static_cast<double>(judged) >= thresholds.poor_ratio;
}

}
