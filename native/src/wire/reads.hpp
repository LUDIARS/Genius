// Domain: service-link
//@spec サービス間の接続
#pragma once
//読むだけの操作 (card.search と service.stats.read)。検査と答えの中身は HTTP の口と同じ service を使う
#include <cstddef>
#include <vector>

#include <celeritas/operation.hpp>

#include "api/services.hpp"
#include "log/warning_sink.hpp"

namespace gn::wire {

inline constexpr std::size_t SEARCHES_AT_ONCE = 16;
//検索が埋まっていても、待たない読み取りが進む数
inline constexpr std::size_t READ_WORKERS = SEARCHES_AT_ONCE + 2;

//services は、返した操作より長く生かす
std::vector<celeritas::Operation> read_operations(const api::ApiServices& services, const log::WarningSink& log);

}
