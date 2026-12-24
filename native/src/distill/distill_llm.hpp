// Domain: distillation
#pragma once
//蒸留に使う LLM の口 (src/distill/distill-llm.ts の移植)
//  system_prompt は Genius が書いた信頼できる指示、prompt は取り込み元やカードから来た信頼できないデータ。
//  backend (claude-cli / ollama) は 2 つを混ぜずに別々の口で渡す
#include <string>
#include <string_view>

#include "readers/source_reader.hpp"

namespace gn::distill {

enum class DistillPurpose {
	cards,
	sensitive_check,
	merge_check,
	categorize,
	contradiction_check,
	seat_classify,
	quality_route,
	question_generation,
	answer_shaping,
	outcome_proposal,	//C++ 版だけ (行動ログからの outcome の案)
};

//Node 版の文字列 ("cards"・"sensitive-check" など)
std::string_view purpose_name(DistillPurpose purpose);

//本文 (文字列) か、頭から何度でも流せる transcript (Tier 2)。リーダの文書の中身と同じ形
using PromptContent = readers::SourceDocumentContent;

struct DistillCompletionRequest {
	DistillPurpose purpose = DistillPurpose::cards;
	std::string system_prompt;
	PromptContent prompt;
};

class DistillLlm {
public:
	virtual ~DistillLlm() = default;
	virtual void assert_ready() = 0;
	virtual std::string complete(const DistillCompletionRequest& request) = 0;
};

}
