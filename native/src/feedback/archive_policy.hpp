// Domain: cli-and-eval
#pragma once
//「poor が多いカードをアーカイブする」規則そのもの (src/feedback/archive-policy.ts、spec/feature/card-feedback.md §4)
//副作用も I/O も持たない関数として切り出し、閾値の妥当性はここのテストだけで確かめられるようにする
#include <cstdint>

#include "domain/feedback.hpp"

namespace gn::feedback {

struct ArchiveThresholds {
	std::int64_t minimum_poor = 0;	//これ未満の poor の件数では落とさない
	double poor_ratio = 0;			//poor / (great + good + poor) がこの値以上なら落とす
};

//蒸留カードは場面依存なので、たまたま合わなかった 1 回では落とさない
inline constexpr ArchiveThresholds DEFAULT_ARCHIVE_THRESHOLDS{ 3, 0.6 };

//minimum_poor は 1 以上の安全な整数、poor_ratio は (0, 1]。外れたら std::invalid_argument
void assert_archive_thresholds(const ArchiveThresholds& thresholds);

//この集計がアーカイブの条件を満たすか。not-in-case は分子にも分母にも入らないので、
//not-in-case だけがいくら積まれても false のまま
bool should_archive(const domain::CardFeedbackSummary& summary, const ArchiveThresholds& thresholds = DEFAULT_ARCHIVE_THRESHOLDS);

}
