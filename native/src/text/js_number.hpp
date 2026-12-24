// Domain: native-foundation
#pragma once
//JavaScript の数値と文字列の変換を同じ結果で行う
//  frontmatter の値 (Number(value))、JSON の数値の書き出し (JSON.stringify)、id の String(value) が Node 版と同じ綴りになる
#include <string>
#include <string_view>

namespace gn::text {

//Number.prototype.toString() (10 進)。NaN・Infinity・-0 ("0") も JS と同じ
std::string js_number_to_string(double value);

//Number(string) (StringToNumber)。前後の JS の空白を落とし、空なら 0、読めなければ NaN。
//0x / 0o / 0b、Infinity、指数表記も JS と同じに受ける
double js_string_to_number(std::string_view text);

}
