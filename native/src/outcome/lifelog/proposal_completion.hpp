// Domain: judgment-outcome
#pragma once
//カードと残した出来事から、ローカルの LLM に outcome の案を出させる (spec/feature/outcome-lifelog.md §5.1)
//  出力は {verdict, adoptedDecision, actualResult, evidence: [出来事の番号 (1 から)], confidence}。verdict が unknown か、
//  根拠の番号が 1 つも無ければ nullopt (推測で verdict を埋めない)
#include <cstddef>
#include <optional>
#include <string>
#include <vector>

#include "distill/distill_llm.hpp"
#include "domain/card.hpp"
#include "json/value.hpp"
#include "outcome/lifelog/lifelog_event.hpp"

namespace gn::outcome {

struct ProposalJudgment {
	std::string verdict;	//"match" | "mismatch"
	std::string adopted_decision;
	std::string actual_result;
	std::vector<std::size_t> evidence;	//渡した events の添字 (0 から、昇順、重複なし)
	double confidence = 0;

	bool operator==(const ProposalJudgment&) const = default;
};

//LLM の出力の検証。合わなければ distill::SchemaError。event_count は渡した出来事の数
std::optional<ProposalJudgment> parse_proposal_judgment(const json::Value& value, std::size_t event_count, const std::string& card_judgment);

//LLM へ渡す要求 (指示と、データとしてのカードと出来事)
distill::DistillCompletionRequest proposal_request(const domain::CloneCard& card, const std::vector<LifelogEvent>& events);

//頼み直しても読めなければ distill::DistillationOutputError
std::optional<ProposalJudgment> judge_outcome(distill::DistillLlm& llm, const domain::CloneCard& card, const std::vector<LifelogEvent>& events);

}
