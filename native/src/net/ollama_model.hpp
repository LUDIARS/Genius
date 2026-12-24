// Domain: native-foundation
#pragma once
//Ollama のモデル名の比べ方 (埋め込みと蒸留の backend で共通。Node 版はそれぞれに同じ関数を持つ)
#include <string_view>

namespace gn::net {

//同じ名前か、":latest" を落とすと同じなら true (Ollama は /api/tags で名前に :latest を付けて返す)
bool ollama_models_match(std::string_view left, std::string_view right);

}
