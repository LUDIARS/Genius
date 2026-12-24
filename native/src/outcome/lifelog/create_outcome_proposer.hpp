// Domain: judgment-outcome
#pragma once
//設定から行動ログの案づくりを組み立てる (spec/feature/outcome-lifelog.md §5.1・§8、W4c)
//  無効 (outcome.lifelog.enabled が false・sources.memoriaBaseUrl が null) なら理由を 1 行出して nullptr。
//  行動ログの行き先はどれも loopback だけ: Memoria・埋め込みの Ollama・判定の Ollama。loopback でなければ config::ConfigError。
//  distill.backend が claude-cli でも、行動ログの判定は必ず Ollama で行う
#include <memory>

#include <portus/db.hpp>

#include "config/types.hpp"
#include "log/warning_sink.hpp"
#include "net/fetch.hpp"
#include "outcome/lifelog/outcome_proposer.hpp"

namespace gn::outcome {

struct OutcomeProposerWiring {
	net::Fetch fetch{};	//Memoria と Ollama への HTTP。空なら portus::fetch
	clock::Clock clock{};
	log::WarningSink warning_sink{};	//空なら stderr
};

std::unique_ptr<OutcomeProposer> create_outcome_proposer(const config::GeniusConfig& config, portus::DbPool& pool, OutcomeProposerWiring wiring = {});

}
