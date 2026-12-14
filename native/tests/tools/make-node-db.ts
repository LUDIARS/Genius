// Node 版 (better-sqlite3 + npm の sqlite-vec) で Genius の DB を作る。C++ 版がそれをそのまま開けることを
// native/tests/db/node_compat_test.cpp が確かめる (ctest の gn.db.node_compat.setup が先にこれを動かす)。
//   npx tsx native/tests/tools/make-node-db.ts <出力先の .db> [--through <版>]
//   --through を付けると、その版までのマイグレーションだけを当て、旧版の DB を模した行を入れる
//   (C++ 版が残りのマイグレーションを当てて上げられることを確かめるため)。
// 合成データだけを書く (実データは使わない)。
import { rmSync } from "node:fs";
import { MIGRATIONS, openDatabase, runMigrations } from "../../../src/db/index.js";

const [target, flag, throughText] = process.argv.slice(2);
if (target === undefined || (flag !== undefined && (flag !== "--through" || throughText === undefined))) {
  throw new Error("usage: make-node-db.ts <output.db> [--through <version>]");
}
const through = throughText === undefined ? undefined : Number(throughText);
if (through !== undefined && !Number.isInteger(through)) {
  throw new Error(`--through must be an integer (got ${throughText})`);
}
for (const suffix of ["", "-wal", "-shm"]) rmSync(`${target}${suffix}`, { force: true });

function unit2(x: number, y: number): Buffer {
  const vector = new Float32Array(1024);
  vector[0] = x;
  vector[1] = y;
  return Buffer.from(vector.buffer);
}

const database = openDatabase(target);
try {
  if (through === undefined) {
    runMigrations(database);
    const insert = database.prepare("INSERT INTO clone_vec(card_id, embedding) VALUES (?, ?)");
    insert.run("node-a", unit2(1, 0));
    insert.run("node-b", unit2(0, 1));
    insert.run("node-c", unit2(0.9, 0.1));
  } else {
    runMigrations(database, MIGRATIONS.filter((migration) => migration.version <= through));
    // 旧版の DB にありそうな行 (カード・質問とその子・評価)。migration 13 の questions 作り直しで消えないことを見る
    database.exec(`
      INSERT INTO clone_cards(
        id, domain, visibility, category, situation, judgment, rationale, tags,
        source_ref, source_tier, confidence, superseded_by, retired_at, created_at, updated_at
      ) VALUES ('NODECARD1', 'work', 'sensitive', 'review', 's', 'j', 'r', '["t"]',
        'fixture:node-card', 1, 0.75, NULL, NULL, 1, 2);
      INSERT INTO questions(
        id, question, context, category, domain, visibility, gap_kind, status, created_at
      ) VALUES ('NODEQ1', 'q', 'c', 'review', 'work', 'sensitive', 'low-confidence', 'answered', 3);
      INSERT INTO question_targets(id, question_id, target_kind, target_id)
        VALUES ('NODET1', 'NODEQ1', 'card', 'NODECARD1');
      INSERT INTO question_answers(id, question_id, text, answered_via, card_id, created_at)
        VALUES ('NODEA1', 'NODEQ1', 'a', 'ui', 'NODECARD1', 4);
      INSERT INTO card_feedback(id, card_id, rating, query_id, source, note, created_at)
        VALUES ('NODEF1', 'NODECARD1', 'good', NULL, 'fixture', NULL, 5);
    `);
  }
  // C++ 側が WAL のまま読めることも確かめたいので明示の checkpoint はしない
} finally {
  database.close();
}
