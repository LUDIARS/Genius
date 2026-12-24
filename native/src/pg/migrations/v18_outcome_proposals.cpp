// Domain: persistence-schema
//PostgreSQL 版の v18: 行動ログからの outcome の案 (spec/feature/outcome-lifelog.md §5.2)。PostgreSQL 版だけの版
//  - card_outcome_proposals: 1 枚に 1 つの案。根拠は種類・日付・Memoria 側の id だけで、行動ログの本文は持たない。
//    decided_verdict は人の決めた verdict (席の提案の decided_seat と同じ役)。案の当たり具合 (§7) をここから数える
//  - card_outcome_proposal_attempts: 案づくりの実行の記録。1 枚の 1 回を 1 行にする (run ごとの件数だけだと、失敗したカードを
//    次の回で拾い直し、unknown のカードを繰り返さない、が両立しない)。中身は結果の種類・エラーの型・飛ばした種類だけ
#include "pg/migrations/migrations.hpp"

#include <array>
#include <string_view>

namespace gn::pg {
namespace {

constexpr std::array<std::string_view, 4> STATEMENTS{
	R"(CREATE TABLE card_outcome_proposals (
		card_id TEXT PRIMARY KEY REFERENCES clone_cards(id) ON DELETE CASCADE,
		verdict TEXT NOT NULL CHECK (verdict IN ('match', 'mismatch')),
		adopted_decision TEXT NOT NULL CHECK (length(adopted_decision) BETWEEN 1 AND 16384),
		actual_result TEXT NOT NULL CHECK (length(actual_result) BETWEEN 1 AND 16384),
		evidence TEXT NOT NULL CHECK (evidence IS JSON ARRAY),
		skipped_kinds TEXT NOT NULL CHECK (skipped_kinds IS JSON ARRAY),
		confidence DOUBLE PRECISION NOT NULL CHECK (confidence >= 0 AND confidence <= 1),
		model TEXT NOT NULL CHECK (length(model) >= 1),
		status TEXT NOT NULL CHECK (status IN ('proposed', 'confirmed', 'rejected')),
		decided_verdict TEXT NULL CHECK (decided_verdict IS NULL OR decided_verdict IN ('match', 'mismatch')),
		decided_by TEXT NULL CHECK (decided_by IS NULL OR length(decided_by) BETWEEN 1 AND 64),
		decided_at BIGINT NULL,
		created_at BIGINT NOT NULL,
		CHECK ((status = 'proposed') = (decided_by IS NULL AND decided_at IS NULL)),
		CHECK (status <> 'proposed' OR decided_verdict IS NULL),
		CHECK (status <> 'confirmed' OR decided_verdict = verdict)
	))",
	"CREATE INDEX idx_card_outcome_proposals_status ON card_outcome_proposals(status, created_at)",
	R"(CREATE TABLE card_outcome_proposal_attempts (
		seq BIGINT GENERATED ALWAYS AS IDENTITY PRIMARY KEY,
		card_id TEXT NOT NULL REFERENCES clone_cards(id) ON DELETE CASCADE,
		result TEXT NOT NULL CHECK (result IN ('proposed', 'unknown', 'failed')),
		error_type TEXT NULL,
		skipped_kinds TEXT NOT NULL CHECK (skipped_kinds IS JSON ARRAY),
		started_at BIGINT NOT NULL,
		finished_at BIGINT NOT NULL,
		CHECK ((result = 'failed') = (error_type IS NOT NULL))
	))",
	"CREATE INDEX idx_card_outcome_proposal_attempts_card ON card_outcome_proposal_attempts(card_id, result)",
};

}

const PgMigration& v18_outcome_proposals() {
	static const PgMigration migration{ 18, "card_outcome_proposals", STATEMENTS };
	return migration;
}

}
