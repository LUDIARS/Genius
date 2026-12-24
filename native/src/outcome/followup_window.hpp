// Domain: judgment-outcome
#pragma once
//「結果は?」を訊いてよいカードの判断日の範囲 (src/outcome/followup-window.ts、spec/feature/judgment-outcome.md §3.1)
//  判断から delay_days 日経ったカードから訊く (既定 14 日)。それより window_days 日以上古いカードは訊かない
//  (導入時に既存の全カードへ一斉に「結果は?」が飛ぶのを防ぐ。過去分は WebUI / API から手で記入する)
#include <cstdint>

namespace gn::outcome {

struct FollowupWindow {
	std::int64_t decided_from = 0;	//判断日 (カードの created_at) がこれ以上 (含む)
	std::int64_t decided_to = 0;	//判断日がこれ以下 (含む)

	bool operator==(const FollowupWindow&) const = default;
};

//now は 0 以上の安全な整数 (Number.isSafeInteger)、delay_days と window_days は 1 以上。外れたら std::out_of_range
FollowupWindow followup_due_window(std::int64_t now, std::int64_t delay_days, std::int64_t window_days);

}
