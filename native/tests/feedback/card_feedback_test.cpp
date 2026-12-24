// Domain: cli-and-eval
//test/card-feedback.test.ts の移植 (W4a は archive policy だけ。CardFeedbackService は評価の repository を移す段で足す)
#include <limits>
#include <stdexcept>

#include "check.hpp"
#include "feedback/archive_policy.hpp"

namespace {

using gn::domain::CardFeedbackSummary;
using gn::feedback::should_archive;

}

GN_TEST("never archives on not-in-case alone, however many arrive") {
	GN_CHECK(!should_archive(CardFeedbackSummary{ .not_in_case = 50 }));
}

GN_TEST("needs both the minimum count and the ratio") {
	//比率は足りるが件数が足りない
	GN_CHECK(!should_archive({ 0, 0, 2, 0 }));
	//件数は足りるが比率が足りない
	GN_CHECK(!should_archive({ 5, 5, 3, 0 }));
	GN_CHECK(should_archive({ 0, 1, 3, 0 }));
}

GN_TEST("ignores not-in-case in the denominator") {
	//not-in-case を分母に入れると 3/13 で閾値を下回り、落ちなくなってしまう
	GN_CHECK(should_archive({ 0, 1, 3, 9 }));
}

GN_TEST("rejects thresholds that would archive on the first poor") {
	GN_CHECK_THROWS_WITH(should_archive({ 0, 0, 1, 0 }, { 0, 0.5 }), std::invalid_argument, "minimumPoor");
	GN_CHECK_THROWS_WITH(should_archive({ 0, 0, 1, 0 }, { 1, 0 }), std::invalid_argument, "poorRatio");
}

//--- C++ 版で足したもの ---

GN_TEST("accepts a ratio of exactly 1 and refuses one above it or not a number") {
	GN_CHECK(should_archive({ 0, 0, 3, 0 }, { 3, 1 }));
	GN_CHECK(!should_archive({ 0, 1, 3, 0 }, { 3, 1 }));
	GN_CHECK_THROWS_WITH(should_archive({}, { 1, 1.01 }), std::invalid_argument, "poorRatio");
	GN_CHECK_THROWS_WITH(should_archive({}, { 1, std::numeric_limits<double>::quiet_NaN() }), std::invalid_argument, "poorRatio");
}

GN_TEST_MAIN()
