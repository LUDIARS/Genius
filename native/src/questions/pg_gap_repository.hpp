// Domain: active-questioning
#pragma once
//Q3 の gap の検出の PostgreSQL 版 (src/questions/gap-repository.ts の移植、spec/feature/active-questioning.md §1、W4b-2)
//  統制語彙の正本は card_categories。ここに写しを持たない (起動時の写しを持つと、実行中に足したカテゴリのカードが黙って general に落ちる)
//  SQLite 版と同じ並びにするための写し方:
//  - id・名前の並びは COLLATE "C"
//  - SQLite の ASC は NULL を先に並べる。PostgreSQL は後に並べるので、NULL を取りうる列は NULLS FIRST を明示する
//  - 改訂の changed_fields (JSON の配列の文字列) は json_array_elements_text で開く (SQLite の json_each)
#include <cstdint>
#include <string>
#include <vector>

#include "domain/card.hpp"
#include "pg/session.hpp"
#include "questions/question_types.hpp"

namespace gn::questions {

class PgGapRepository {
public:
	//card_categories に general が無ければ std::runtime_error
	explicit PgGapRepository(pg::Session& session);

	//threshold は (0, 1)、limit は 1 以上の安全な整数。外れたら std::invalid_argument (以下同じ)
	std::vector<GapEvidence> list_low_confidence(double threshold, std::int64_t limit);
	std::vector<GapEvidence> list_retrieval_misses(double threshold, std::int64_t limit);
	std::vector<GapEvidence> list_curation(std::int64_t limit);
	std::vector<GapEvidence> list_category_gaps(std::int64_t limit);
	//active なカードの全部 (id のバイト順)
	std::vector<domain::CloneCard> list_active_cards();

private:
	bool has_category(const std::string& name);
	std::string category_or_fallback(const std::optional<std::string>& category);
	GapEvidence card_gap(const std::string& gap_kind, const domain::CloneCard& card, json::Value signal);

	pg::Session& session_;
};

}
