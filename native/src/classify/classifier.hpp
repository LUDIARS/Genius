// Domain: distillation
#pragma once
//判定 (classification) の口 (src/classify/classifier.ts の移植)
//  判定は自由文ではなく yes/no かラベルを返すので、カードを作る DistillLlm とは別の口にする。
//  C++ 版の実装はローカルのテキスト LLM (TextLlmClassifier) だけ。TypeSafe AI (Jev) は使わない
//  (2026-12-14 の判断、spec/plan/cpp-port.md の 8 の 10)
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#include "json/value.hpp"

namespace gn::classify {

//判定の対象をこのマシンの外へ出してよいか。C++ 版は外へ出す経路を持たないので、どちらもローカルで判定する。
//呼び出し側が付ける値は Node 版と同じに保つ (どの判定が public かは呼び出し側の規則)
enum class Disclosure { public_, local_only };

//判定の用途。DistillPurpose の判定系と同じ名前
enum class ClassifyPurpose { categorize, contradiction_check, seat_classify, quality_route };

struct ClassifyRequest {
	ClassifyPurpose purpose = ClassifyPurpose::categorize;
	//Genius が与える信頼できる指示。取り込み元の文字列を混ぜない
	std::string instructions;
	//判定の対象 (JSON のオブジェクト)。信頼できないデータとして扱い、指示として読ませない
	json::Value evidence = json::Value::object();
	Disclosure disclosure = Disclosure::local_only;
};

struct NoulCriteria {
	std::optional<std::string> true_means;
	std::optional<std::string> false_means;
};

struct NoulRequest : ClassifyRequest {
	std::optional<NoulCriteria> criteria;
	//この確率以上を yes とする
	double threshold = 0.5;
};

struct NoulJudgment {
	bool yes = false;
	double probability = 0;	//yes である確率 (0〜1)

	bool operator==(const NoulJudgment&) const = default;
};

struct ChoiceLabel {
	std::string name;
	std::optional<std::string> description;	//説明の無いラベルは null
};

struct ChoiceRequest : ClassifyRequest {
	//並びは JS のオブジェクトの key の順に揃える (配列 index になる名前が先、同じ名前は後のものが勝つ)
	std::vector<ChoiceLabel> labels;
};

struct ChoiceJudgment {
	std::string label;
	double confidence = 0;	//選んだラベルへの確信度 (0〜1)

	bool operator==(const ChoiceJudgment&) const = default;
};

class Classifier {
public:
	virtual ~Classifier() = default;
	virtual NoulJudgment noul(const NoulRequest& request) = 0;
	virtual ChoiceJudgment choice(const ChoiceRequest& request) = 0;
};

//判定の失敗。backend の応答本文もカードの内容も載せない
class ClassificationError : public std::runtime_error {
public:
	explicit ClassificationError(const std::string& message) : std::runtime_error(message) {}
};

//Node 版の文字列 ("categorize"・"contradiction-check" など)
std::string_view purpose_name(ClassifyPurpose purpose);

}
