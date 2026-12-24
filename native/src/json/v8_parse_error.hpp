// Domain: native-foundation
#pragma once
//V8 の JSON.parse が出す SyntaxError の文面に「at position N」が付くか、付くなら N はいくつかを求める
//  json-completion は失敗の要約に「SyntaxError(position N)」か「SyntaxError」だけを残す (LLM の出力は写さない)。
//  その要約は ingest_failures に残るので Node 版と同じにしたい。V8 の json-parser の報告の仕方をまねる:
//    - 位置が付く: 期待した記号が無い (':'・','/'}'・','/']'・プロパティ名)、文字列と数の中の誤り、値の後ろの余計な文字、
//      リテラル (true など) の途中に数か '"' が来たとき
//    - 位置が付かない: 値の位置で入力が終わった・値になれない文字が来た ("Unexpected token"・"Unexpected end")
//  N は UTF-16 の位置。空白は SP・HT・LF・CR だけ (JSON の文法どおり)
#include <cstddef>
#include <optional>
#include <string_view>

namespace gn::json {

//text が正しい JSON のときも std::nullopt
std::optional<std::size_t> v8_json_error_position(std::string_view text);

}
