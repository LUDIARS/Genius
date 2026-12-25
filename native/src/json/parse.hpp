// Domain: native-foundation
#pragma once
//JSON.parse と同じ文法で読む (空白は SP・HT・LF・CR だけ、末尾の , や注釈は不可)
//  入力は正しい UTF-8 (text::decode_utf8_lossy を通したもの) を前提にする
#include <stdexcept>
#include <string>
#include <string_view>

#include "json/value.hpp"

namespace gn::json {

class ParseError : public std::runtime_error {
public:
	using std::runtime_error::runtime_error;
};

//入れ子の深さの上限。JS の JSON.parse に上限は無い (メモリまで) が、読むのも書くのも片付けるのも再帰なので置く
//  Windows のスレッドのスタック (1 MiB) でも溢れない深さにする。ここを越えた入力は ParseError になる
inline constexpr std::size_t MAX_PARSE_DEPTH = 512;

Value parse(std::string_view text);

}
