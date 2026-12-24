// Domain: service-runtime
#pragma once
//サーバと runtime を順に閉じる (src/runtime/shutdown-resources.ts の移植)
#include <functional>

namespace gn::runtime {

//サーバを閉じるのに失敗しても runtime は必ず閉じる。片方の失敗はその例外、両方の失敗は両方の文面を持つ std::runtime_error
//("Server and Genius runtime shutdown both failed: …")
void close_server_and_runtime(const std::function<void()>& close_server, const std::function<void()>& close_runtime);

}
