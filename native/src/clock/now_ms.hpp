// Domain: native-foundation
#pragma once
//今の時刻 (epoch ms)。Node 版の Date.now() に当たる。repository は時計を差し替えられるようにし、既定でこれを使う
#include <cstdint>
#include <functional>

namespace gn::clock {

std::int64_t now_ms();

using Clock = std::function<std::int64_t()>;

}
