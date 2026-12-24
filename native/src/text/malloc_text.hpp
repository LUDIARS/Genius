// Domain: native-foundation
#pragma once
//C の関数が malloc で確保して返す文字列の持ち主。途中で例外が出ても free する
#include <cstdlib>
#include <memory>

namespace gn::text {

struct FreeMalloc {
	void operator()(char* value) const noexcept { std::free(value); }
};

using MallocText = std::unique_ptr<char, FreeMalloc>;

}
