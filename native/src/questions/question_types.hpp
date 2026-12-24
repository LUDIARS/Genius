// Domain: active-questioning
#pragma once
//能動学習の gap と質問の共通の型 (src/questions/types.ts の移植、spec/feature/active-questioning.md §1・§2.1)
//  統制語彙 (gap_kind / target_kind / status / answered_via) は DB の CHECK (基準 v13) と対で持つ
#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "domain/card.hpp"
#include "json/value.hpp"

namespace gn::questions {

inline constexpr std::array<std::string_view, 5> GAP_KINDS = { "low-confidence", "contradiction", "category-gap", "retrieval-miss", "curation" };
inline constexpr std::array<std::string_view, 5> QUESTION_TARGET_KINDS = { "card", "card-context", "card-pair", "query_log", "category" };
//dismissed = 人が却下した。discarded = 元のセッションの終了を確かめたうえでシステムが外した (spec/feature/operations.md §14)。どちらも終端
inline constexpr std::array<std::string_view, 4> QUESTION_STATUSES = { "open", "answered", "dismissed", "discarded" };
inline constexpr std::array<std::string_view, 2> ANSWERED_VIA = { "ui", "discord" };
//再び訊かない対象の種別。基準の部分 UNIQUE 索引 idx_question_targets_dedupe の WHERE と同じ集合 (card-context は矛盾の根拠の表示用で重複してよい)
inline constexpr std::array<std::string_view, 4> DEDUPE_TARGET_KINDS = { "card", "card-pair", "query_log", "category" };
inline constexpr std::size_t MAX_QUESTION_TEXT_LENGTH = 16'384;
inline constexpr std::size_t MAX_QUESTION_TARGET_ID_LENGTH = 4'096;

struct QuestionTarget {
	std::string kind;	//QUESTION_TARGET_KINDS
	std::string id;

	bool operator==(const QuestionTarget&) const = default;
};

struct GapEvidence {
	std::string gap_kind;
	std::string domain;
	std::string visibility;
	std::string category;
	QuestionTarget primary_target;		//run をまたいだ重複の排除はこの対象で見る
	std::vector<QuestionTarget> targets;	//保存する根拠 (重複してよい card-context も含む)
	json::Value prompt_evidence = json::Value::object();	//蒸留の backend へ渡す信頼できないローカルの根拠

	bool operator==(const GapEvidence&) const = default;
};

struct GeneratedQuestion {
	std::string question;
	std::string context;
	std::string category;
	std::string domain;
	std::string visibility;
	std::string gap_kind;
	std::vector<QuestionTarget> targets;

	bool operator==(const GeneratedQuestion&) const = default;
};

struct QuestionRecord : GeneratedQuestion {
	std::string id;
	std::string status;
	std::optional<std::int64_t> asked_at;
	std::optional<std::int64_t> answered_at;
	std::optional<std::string> discord_message_id;
	std::int64_t created_at = 0;
	std::optional<std::int64_t> discarded_at;	//status = discarded のときだけ
	std::optional<std::string> discard_reason;

	bool operator==(const QuestionRecord&) const = default;
};

struct QuestionAnswerRecord {
	std::string id;
	std::string question_id;
	std::string text;
	std::string answered_via;
	std::optional<std::string> answered_by;	//null = 誰の判断か同定できなかった経路
	std::optional<std::string> card_id;		//この回答から作ったカード。作るまでは null
	std::int64_t created_at = 0;

	bool operator==(const QuestionAnswerRecord&) const = default;
};

//レビュー画面が 1 往復で扱えるだけを持つキューの 1 件 (§3.1)
struct QuestionQueueEntry : QuestionRecord {
	std::vector<QuestionAnswerRecord> answers;
	std::optional<std::pair<std::string, std::string>> pair_card_ids;	//card-pair の 2 枚 (昇順)

	bool operator==(const QuestionQueueEntry&) const = default;
};

struct ContradictionPair {
	domain::CloneCard left;
	domain::CloneCard right;
	double situation_similarity = 0;
	double judgment_similarity = 0;
};

//対の重複排除の鍵 (§1.1): 前後の空白を除いた 2 つの id を昇順に ":" でつなぐ。空・同じ id は std::invalid_argument
std::string canonical_card_pair_id(std::string_view left_id, std::string_view right_id);
//canonical_card_pair_id の逆。2 つに割れない・正規の形でない id は std::runtime_error (半分だけ読まない)。
//片方が空・同じ id は std::invalid_argument
std::pair<std::string, std::string> split_card_pair_id(std::string_view pair_id);

}
