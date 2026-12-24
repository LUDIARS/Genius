// Domain: active-questioning
#pragma once
//質問のキューへの追加の PostgreSQL 版 (src/questions/question-repository.ts の移植、spec/feature/active-questioning.md §2.1、W4b-2)
//  上限 (maxOpen) の判定と対象の重複の排除は 1 つの transaction の中で行い、上限を超えた・既に訊いた対象は
//  黙って飛ばさずに専用の例外で返す。transaction は questions を EXCLUSIVE で押さえる (Node 版の BEGIN IMMEDIATE に当たる:
//  別の接続から同時に追加しても上限を超えない。読むだけの接続は止めない)
#include <cstdint>

#include "clock/now_ms.hpp"
#include "ids/ulid.hpp"
#include "pg/session.hpp"
#include "questions/question_types.hpp"

namespace gn::questions {

struct PgQuestionRepositoryOptions {
	clock::Clock clock;			//空なら now_ms
	ids::IdFactory id_factory;	//空なら ULID
};

class PgQuestionRepository {
public:
	explicit PgQuestionRepository(pg::Session& session, PgQuestionRepositoryOptions options = {});

	std::int64_t open_count();
	//重複を排除する種別 (card・card-pair・query_log・category) の対象を既に訊いたか。card-context はいつも false
	bool has_target(const QuestionTarget& target);
	//max_open が 1 以上の安全な整数でなければ std::invalid_argument。入力が不正なら domain::ValidationError。
	//上限なら QuestionCapacityError、既に訊いた対象があれば QuestionTargetAlreadyAskedError (どれも何も書かない)
	QuestionRecord create_open(const GeneratedQuestion& input, std::int64_t max_open);

private:
	pg::Session& session_;
	clock::Clock clock_;
	ids::IdFactory id_factory_;
};

}
