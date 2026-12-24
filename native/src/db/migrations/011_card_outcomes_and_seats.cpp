// Domain: persistence-schema
//migration 11: 判断の outcome 記録と席タグ (src/db/migrations/011-card-outcomes-and-seats.ts、spec/feature/judgment-outcome.md)。
//すべて別の表で持ち、clone_cards には列を足さない。語彙と上限は domain/ が正本 (CHECK に二重に書かない)
#include "db/migrations/migrations.hpp"

#include "db/migrations/migration_support.hpp"

#include <string>

#include "domain/card.hpp"
#include "domain/outcome.hpp"
#include "domain/seat.hpp"

namespace gn::db::migrations {

namespace {

void up(lapilli::sqlite::Database& database) {
	database.exec(std::string(R"SQL(
      CREATE TABLE IF NOT EXISTS card_outcomes (
        card_id          TEXT PRIMARY KEY REFERENCES clone_cards(id) ON DELETE CASCADE,
        adopted_decision TEXT NOT NULL CHECK (
          length(adopted_decision) BETWEEN 1 AND )SQL") + std::to_string(domain::MAX_OUTCOME_TEXT_LENGTH) + R"SQL(
        ),
        actual_result    TEXT NOT NULL CHECK (
          length(actual_result) BETWEEN 1 AND )SQL" + std::to_string(domain::MAX_OUTCOME_TEXT_LENGTH) + R"SQL(
        ),
        verdict          TEXT NOT NULL CHECK (verdict IN ()SQL" + sql_in_list(domain::OUTCOME_VERDICTS) + R"SQL()),
        recorded_by      TEXT NOT NULL CHECK (length(recorded_by) BETWEEN 1 AND )SQL" + std::to_string(domain::MAX_DECISION_AUTHOR_LENGTH) + R"SQL(),
        recorded_via     TEXT NOT NULL CHECK (recorded_via IN ()SQL" + sql_in_list(domain::OUTCOME_RECORDED_VIA) + R"SQL()),
        recorded_at      INTEGER NOT NULL
      );

      -- 「結果は?」の配信記録 (§3)。1 枚につき 1 回しか訊かない。
      CREATE TABLE IF NOT EXISTS card_outcome_followups (
        card_id            TEXT PRIMARY KEY REFERENCES clone_cards(id) ON DELETE CASCADE,
        discord_message_id TEXT NOT NULL UNIQUE CHECK (length(discord_message_id) BETWEEN 1 AND 64),
        asked_at           INTEGER NOT NULL,
        answered_at        INTEGER NULL
      );
      CREATE INDEX IF NOT EXISTS idx_card_outcome_followups_open
        ON card_outcome_followups(asked_at) WHERE answered_at IS NULL;

      -- 人間が確定した席 (§4)。席の無いカードは行を持たない。
      CREATE TABLE IF NOT EXISTS card_seats (
        card_id      TEXT PRIMARY KEY REFERENCES clone_cards(id) ON DELETE CASCADE,
        seat         TEXT NOT NULL CHECK (seat IN ()SQL" + sql_in_list(domain::JUDGMENT_SEATS) + R"SQL()),
        confirmed_by TEXT NOT NULL CHECK (length(confirmed_by) BETWEEN 1 AND )SQL" + std::to_string(domain::MAX_DECISION_AUTHOR_LENGTH) + R"SQL(),
        confirmed_at INTEGER NOT NULL
      );
      CREATE INDEX IF NOT EXISTS idx_card_seats_seat ON card_seats(seat);

      -- 分類の提案 (§4)。提案は AI、確定は人間。
      CREATE TABLE IF NOT EXISTS card_seat_proposals (
        card_id       TEXT PRIMARY KEY REFERENCES clone_cards(id) ON DELETE CASCADE,
        proposed_seat TEXT NULL CHECK (proposed_seat IS NULL OR proposed_seat IN ()SQL" + sql_in_list(domain::JUDGMENT_SEATS) + R"SQL()),
        confidence    REAL NOT NULL CHECK (confidence >= 0 AND confidence <= 1),
        status        TEXT NOT NULL CHECK (status IN ()SQL" + sql_in_list(domain::SEAT_PROPOSAL_STATUSES) + R"SQL()),
        decided_seat  TEXT NULL CHECK (decided_seat IS NULL OR decided_seat IN ()SQL" + sql_in_list(domain::JUDGMENT_SEATS) + R"SQL()),
        decided_by    TEXT NULL CHECK (decided_by IS NULL OR length(decided_by) BETWEEN 1 AND )SQL" + std::to_string(domain::MAX_DECISION_AUTHOR_LENGTH) + R"SQL(),
        decided_at    INTEGER NULL,
        created_at    INTEGER NOT NULL,
        CHECK ((status = 'proposed') = (decided_by IS NULL AND decided_at IS NULL))
      );
      CREATE INDEX IF NOT EXISTS idx_card_seat_proposals_status
        ON card_seat_proposals(status, created_at);
    )SQL");
}

}

Migration card_outcomes_and_seats_migration() {
	return { 11, R"SQL(card outcomes, outcome follow-ups and judgment seats)SQL", false, &up };
}

}
