import { DISCARD_REASONS } from "../../domain/discard.js";
import type { Migration } from "./types.js";

interface TableColumnRow {
  name: string;
}

const REASONS = DISCARD_REASONS.map((reason) => `'${reason}'`).join(", ");

/**
 * discard 状態 (spec/feature/operations.md §14、2026-11-24 neco 指示)。
 *
 * 終了したセッション由来で人間の答えが無い判断・質問を、学習と判断に使う経路から
 * 外す。retire (人が落とした) や dismissed (人が却下した) とは別の状態で、
 * 「人間の判断を一度も持たなかった」ことを表す。
 *
 * - `clone_cards`: `discarded_at` / `discard_reason` を NULL 可で足す。既存行は
 *   NULL = 非 discard のまま (backfill しない — 既存行の一括 discard は運用判断)。
 *   2 列は揃って NULL か揃って非 NULL。
 * - `questions`: status の CHECK に `discarded` を足すため表を作り直す (SQLite は
 *   CHECK を ALTER できない)。全行をそのまま写すのでデータは失わない
 *   (007 の question_targets 作り直しと同じ扱い)。`question_targets` /
 *   `question_answers` が参照する親表なので `rebuildsReferencedTable` で外部キー
 *   検査を外し、commit 前に `foreign_key_check` で確かめる。
 */
export const discardEndedSessionMigration: Migration = {
  version: 13,
  name: "discarded state for judgments and questions from ended sessions",
  rebuildsReferencedTable: true,
  up(database) {
    const hasColumn = (table: string, column: string): boolean =>
      database
        .prepare<[], TableColumnRow>(`PRAGMA table_info('${table}')`)
        .all()
        .some((row) => row.name === column);

    if (!hasColumn("clone_cards", "discarded_at")) {
      database.exec(
        `ALTER TABLE clone_cards ADD COLUMN discarded_at INTEGER NULL
           CHECK (discarded_at IS NULL OR discarded_at > 0)`,
      );
    }
    if (!hasColumn("clone_cards", "discard_reason")) {
      database.exec(
        `ALTER TABLE clone_cards ADD COLUMN discard_reason TEXT NULL
           CHECK ((discard_reason IS NULL) = (discarded_at IS NULL)
             AND (discard_reason IS NULL OR discard_reason IN (${REASONS})))`,
      );
    }
    // 活性判定は discarded_at IS NULL でほぼ全行に一致するので、004 の retired_at と
    // 同じく discard 済みだけを覆う部分索引にする。
    database.exec(`
      CREATE INDEX IF NOT EXISTS idx_clone_cards_discarded_at
        ON clone_cards(discarded_at) WHERE discarded_at IS NOT NULL;
    `);

    if (hasColumn("questions", "discarded_at")) return;
    database.exec(`
      CREATE TABLE questions_v13 (
        id TEXT PRIMARY KEY,
        question TEXT NOT NULL,
        context TEXT NOT NULL,
        category TEXT NOT NULL REFERENCES card_categories(name),
        domain TEXT NOT NULL CHECK (domain IN ('work', 'hobby')),
        visibility TEXT NOT NULL CHECK (visibility IN ('public', 'sensitive')),
        gap_kind TEXT NOT NULL CHECK (gap_kind IN (
          'low-confidence', 'contradiction', 'category-gap', 'retrieval-miss', 'curation'
        )),
        status TEXT NOT NULL DEFAULT 'open' CHECK (status IN (
          'open', 'answered', 'dismissed', 'discarded'
        )),
        asked_at INTEGER NULL,
        answered_at INTEGER NULL,
        discord_message_id TEXT NULL,
        created_at INTEGER NOT NULL,
        discarded_at INTEGER NULL CHECK (discarded_at IS NULL OR discarded_at > 0),
        discard_reason TEXT NULL CHECK (discard_reason IS NULL OR discard_reason IN (${REASONS})),
        CHECK ((status = 'discarded') = (discarded_at IS NOT NULL)),
        CHECK ((discard_reason IS NULL) = (discarded_at IS NULL))
      );

      INSERT INTO questions_v13(
        id, question, context, category, domain, visibility, gap_kind, status,
        asked_at, answered_at, discord_message_id, created_at
      )
      SELECT id, question, context, category, domain, visibility, gap_kind, status,
             asked_at, answered_at, discord_message_id, created_at
        FROM questions;
      DROP TABLE questions;
      ALTER TABLE questions_v13 RENAME TO questions;

      CREATE INDEX IF NOT EXISTS idx_questions_status ON questions(status);
    `);
  },
};
