// Domain: distillation
#pragma once
//文書からカードを蒸留して保存する (src/distill/distillation-service.ts の移植)
//  1. LLM にカードの候補を出させ、統制語彙の enum まで検証する (json-completion)
//  2. 候補ごとに公開の確認 (PublicCardGate) を通し、内容から作った source_ref で冪等にする
//  3. 似たカードがあれば LLM に統合を問い、統合したら古いカードを置き換える
#include <optional>
#include <string>
#include <vector>

#include "distill/distill_llm.hpp"
#include "distill/public_card_gate.hpp"
#include "domain/card.hpp"
#include "elegantia/saved_card_sink.hpp"
#include "readers/source_reader.hpp"

namespace gn::distill {

//カードの保存先。実装 (SqliteDistillationCardGateway) は W4 の CardService と一緒に移す
class DistillationCardGateway {
public:
	virtual ~DistillationCardGateway() = default;
	virtual std::optional<domain::CloneCard> find_by_source_ref(const std::string& source_ref) = 0;
	virtual std::optional<domain::CloneCard> find_duplicate(const domain::DistilledCard& card, double threshold) = 0;
	virtual domain::CloneCard save_checked(const domain::CreateCardInput& input) = 0;
	virtual domain::CloneCard replace_checked(const domain::CreateCardInput& input, const std::string& superseded_card_id) = 0;
};

struct DistillationResult {
	int cards_created = 0;
	int cards_merged = 0;

	bool operator==(const DistillationResult&) const = default;
};

struct DiscardedDistillationResult {
	//discarded として新たに保存したカード数。同じ source_ref が既にあれば数えない
	int cards_discarded = 0;

	bool operator==(const DiscardedDistillationResult&) const = default;
};

//参照で受け取るものはサービスより長く生きること
struct DistillationServiceOptions {
	DistillationCardGateway* card_gateway = nullptr;
	//起動時に card_categories から読んだ統制語彙
	std::vector<std::string> category_names;
	DistillLlm* llm = nullptr;
	std::string prompt;
	PublicCardGate* public_card_gate = nullptr;
	//null = Elegantia との連携なし
	elegantia::SavedCardSink* saved_card_sink = nullptr;
};

class DistillationService {
public:
	//prompt が空白だけ・語彙が不正・必須の口が null なら std::invalid_argument
	explicit DistillationService(DistillationServiceOptions options);

	DistillationResult distill(const readers::SourceDocument& document);
	//終わったセッション由来で人間の答えが無い判断を、最初から discarded として保存する
	//(spec/feature/operations.md 14)。重複の統合も Elegantia の受け口も通さない
	DiscardedDistillationResult distill_discarded(const readers::SourceDocument& document, const std::string& reason);

private:
	std::vector<domain::DistilledCard> extract_candidates(const readers::SourceDocument& document);
	std::optional<domain::DistilledCard> request_merge(const domain::CloneCard& existing, const domain::DistilledCard& incoming);
	void notify_saved(const domain::CloneCard& card);

	DistillationServiceOptions options_;
};

//内容に錨を下ろした source_ref ("<文書の source_ref>#card-sha256-<hex>")。category は digest に入れない
//(カテゴリ導入前に蒸留したカードの source_ref を変えず、取り込み直しを冪等に保つため)
std::string content_anchored_source_ref(const std::string& document_source_ref, const domain::DistilledCard& card);

}
