// Domain: native-foundation
#pragma once
//ULID を作る (Node 版が使う npm の ulid と同じ形: 時刻 48 bit + 乱数 80 bit、Crockford base32 の 26 文字)
//  乱数は OpenSSL の CSPRNG (Portus の random_bytes)。同じミリ秒の中の順序は保証しない (npm の ulid() と同じ)
#include <cstdint>
#include <functional>
#include <string>

namespace gn::ids {

std::string ulid();
std::string ulid_at(std::int64_t epoch_ms, const std::string& random10);	//random10 は 10 バイト (テスト用に分けてある)

using IdFactory = std::function<std::string()>;

}
