// Domain: judgment-outcome
#pragma once
//席の判定に渡すラベルと、判定が返したラベルの読み方 (src/seats/seat-label.ts、spec/feature/judgment-outcome.md §4.2)
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "classify/classifier.hpp"

namespace gn::seats {

//判定の backend へ渡すラベルの一覧 (9 席 + 「どれにも当たらない」)
std::vector<classify::ChoiceLabel> seat_classifier_labels();

//判定の backend が返したラベル → 提案する席。none は std::nullopt (席なしの提案)。
//語彙の外は読み替えずに投げる (近い席へ丸めると、人間の確定画面に根拠の無い提案が並ぶ)
std::optional<std::string> to_proposed_seat(std::string_view label);

}
