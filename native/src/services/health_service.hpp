// Domain: http-api
#pragma once
//死活と準備の状態 (src/services/health-service.ts の移植、spec/feature/operations.md §9、W4b-4)
//  /healthz はこのプロセスが応答できているかだけを答える (I/O なし)。依存の遅さを生存の判定に混ぜると、生きているサービスを
//  落ちていると報告する (依存込みの応答は実測 0.8〜1 秒で、Excubitor の probe の予算 1 秒を超えることがあった)。
//  依存込みの判定は /readyz: Ollama とカードの件数を見て、埋め込みが使えなければ ok = false (503)
//@implements SPEC-GENIUS-HEALTH-READINESS
#include <cstdint>
#include <string>

#include "embedding/types.hpp"
#include "log/warning_sink.hpp"
#include "services/card_service.hpp"

namespace gn::services {

struct HealthStatus {
	bool ok = true;
};

struct ReadinessStatus {
	bool ok = false;
	std::string model;
	std::int64_t cards = 0;	//active なカードの件数
	bool ollama = false;
	bool build_stale = false;	//動いているビルドが今のソースより古い疑いがあるか

	bool operator==(const ReadinessStatus&) const = default;
};

class HealthService {
public:
	//build_stale は起動時に 1 度だけ判定した値 (SPEC-GENIUS-BUILD-FRESHNESS)
	HealthService(CardService& cards, embedding::EmbeddingClient& embedder, bool build_stale, log::WarningSink warning_sink = {});

	HealthStatus get() const { return {}; }
	//Ollama の失敗は警告に出して ollama = false。DB の失敗は投げる
	ReadinessStatus ready();

private:
	CardService& cards_;
	embedding::EmbeddingClient& embedder_;
	bool build_stale_;
	log::WarningSink warning_sink_;
};

}
