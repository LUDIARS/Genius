// Domain: cards-store
#pragma once
//JS の Number.isSafeInteger に当たる範囲 (件数・上限の引数の検査を Node 版と同じにする)
#include <cstdint>

namespace gn::domain {

inline constexpr std::int64_t MAX_SAFE_INTEGER = 9'007'199'254'740'991;

//1 以上の安全な整数か (Node 版の `!Number.isSafeInteger(n) || n <= 0` の否定)
constexpr bool is_positive_safe_integer(std::int64_t value) { return value > 0 && value <= MAX_SAFE_INTEGER; }

}
