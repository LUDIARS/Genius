// Domain: native-foundation
#pragma once
//new Date(ms).toISOString() と同じ綴り (YYYY-MM-DDTHH:mm:ss.sssZ。0〜9999 年の外は ±YYYYYY)
#include <cstdint>
#include <string>

namespace gn::text {

//Date の範囲 (±8.64e15 ms) の外なら std::out_of_range (toISOString の RangeError)
std::string js_iso_string(std::int64_t epoch_ms);

}
