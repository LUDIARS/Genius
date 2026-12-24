// Domain: active-questioning
#pragma once
//質問のキューの読みと遷移の PostgreSQL 版 (src/questions/question-queue-repository.ts の移植、spec/feature/active-questioning.md §3.1、W4b-2)
//  追加と run をまたいだ重複の排除は PgQuestionRepository。ここはレビューが既にある質問にすること (一覧・回答・却下・
//  回答から作ったカードの紐付け) を持つ
//  - 遷移の transaction は質問の行を FOR UPDATE で押さえる (Node 版の BEGIN IMMEDIATE に当たる)
//  - 並びの id は COLLATE "C" (SQLite の BINARY と同じバイト順)、根拠は記録した順 (v16 の seq)
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "clock/now_ms.hpp"
#include "ids/ulid.hpp"
#include "pg/session.hpp"
#include "questions/question_types.hpp"

namespace gn::questions {

struct ListQuestionsInput {
	std::optional<std::string> status;	//省略なら discarded 以外の全部。discarded は明示したときだけ読む
	std::int64_t limit = 0;
	std::int64_t offset = 0;
};

struct RecordAnswerInput {
	std::optional<std::string> answered_by;	//誰の判断か。同定できない経路は null
	std::string question_id;
	std::string text;
	std::string answered_via;	//ANSWERED_VIA
};

struct PgQuestionQueueRepositoryOptions {
	clock::Clock clock;			//空なら now_ms
	ids::IdFactory id_factory;	//空なら ULID
};

//@implements SPEC-GENIUS-ACTIVE-QUESTION-QUEUE
class PgQuestionQueueRepository {
public:
	explicit PgQuestionQueueRepository(pg::Session& session, PgQuestionQueueRepositoryOptions options = {});

	//新しい順。status が語彙の外なら domain::ValidationError
	std::vector<QuestionQueueEntry> list(const ListQuestionsInput& input);
	std::optional<QuestionQueueEntry> get(const std::string& id);
	//Discord へまだ出していない open の質問 (古い順)。visibility では絞らない (sensitive も専用の genius チャンネルへ出す、§3.2)。
	//矛盾の質問は勝ちカードを選ぶ必要があり WebUI でしか答えられないので出さない
	//@implements SPEC-GENIUS-ACTIVE-QUESTION-DISCORD
	std::vector<QuestionQueueEntry> list_unasked(std::int64_t limit);
	std::optional<QuestionQueueEntry> find_by_discord_message_id(const std::string& discord_message_id);
	//返信を待っている最古の asked_at。覚えたカーソルからではなくここから読むので、再起動しても取りこぼさない
	std::optional<std::int64_t> earliest_outstanding_asked_at();
	//回答者の言葉をそのまま保存する。カードは後で complete_answer で紐付ける (蒸留に失敗しても回答を失わず、質問も閉じない)。
	//同じ文面・経路・回答者の繰り返しは保存済みの行を返す。無い質問は QuestionNotFoundError、open でなければ QuestionNotOpenError、
	//別の回答が保存済みでカード待ちなら QuestionAnswerPendingError。入力が不正なら domain::ValidationError
	QuestionAnswerRecord record_answer(const RecordAnswerInput& input);
	//作ったカードを紐付けて質問を閉じる (1 つの transaction)。同じカードでの繰り返しはそのまま返す
	QuestionAnswerRecord complete_answer(const std::string& answer_id, const std::string& card_id);
	//open でなければ QuestionNotOpenError、カード待ちの回答があれば QuestionAnswerPendingError
	void dismiss(const std::string& id);
	//open で回答の行が 1 つも無い質問だけを discarded にする (§14)。外せたときだけ true。reason が語彙の外なら ValidationError
	bool discard(const std::string& id, const std::string& reason);
	//無い質問は QuestionNotFoundError
	void mark_asked(const std::string& id, const std::string& discord_message_id, std::optional<std::int64_t> asked_at = std::nullopt);

private:
	std::string require_status_for_update(const std::string& id);
	std::optional<QuestionAnswerRecord> pending_answer(const std::string& question_id);
	std::vector<QuestionQueueEntry> hydrate(const std::vector<portus::DbRow>& rows);

	pg::Session& session_;
	clock::Clock clock_;
	ids::IdFactory id_factory_;
};

}
