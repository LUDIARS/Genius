// Domain: native-foundation
#pragma once
//HTTP の 1 往復 (portus::fetch)。リーダ・埋め込み・蒸留の backend は差し替えられるように、これを受け取る
//  Node 版の fetchImplementation / options.fetch に当たる。空のものを渡されたら portus::fetch を使う
#include <functional>
#include <string>

#include <portus/net.hpp>

namespace gn::net {

using Fetch = std::function<portus::FetchResponse(const std::string& url, const portus::FetchRequest& request)>;

//fetch が空なら portus::fetch
Fetch or_default(Fetch fetch);

//Node の AbortSignal.timeout(ms) に渡す値の検査に使う上限 (Number.MAX_SAFE_INTEGER)。Portus の timeout_ms は int なので
//それより長い待ちは INT_MAX に丸める (24 日を超える待ちは事実上無期限)
int clamp_timeout_ms(long long timeout_ms);

}
