// データの移行 (genius migrate-data、spec/plan/cpp-port-cutover.md の 3 章) の Node 版と C++ 版の互換。
//   npx tsx native/tests/tools/data-migration-compat.ts <services-compat.ts が写した .db> <出力先の .json>
// 検索と service の手順を終えた DB に、残りの表の行を本物の repository で足し (移す表の全部に行があるようにする)、
// 移した後に同じはずの読み出しの答えを書き出す。C++ 版 (native/tests/data_migration/node_compat_test.cpp) が PostgreSQL へ
// 移してから同じ読み出しを比べる。合成データだけを使う。
import { writeFileSync } from "node:fs";

import { CategoryRepository } from "../../../src/categories/category-repository.js";
import { openDatabase } from "../../../src/db/database.js";
import { ElegantiaOutbox } from "../../../src/elegantia/elegantia-outbox.js";
import { EmbeddingCache } from "../../../src/embedding/cache.js";
import { EmbeddingModelRegistry } from "../../../src/embedding/model-registry.js";
import { CardFeedbackRepository } from "../../../src/feedback/feedback-repository.js";
import { SqliteIngestFailureStore } from "../../../src/ingest/sqlite-ingest-failure-store.js";
import { SqliteIngestRunStore, SqliteIngestStateStore } from "../../../src/ingest/sqlite-ingest-stores.js";
import { OutcomeFollowupRepository } from "../../../src/outcome/followup-repository.js";
import { CardOutcomeRepository } from "../../../src/outcome/outcome-repository.js";
import { SqliteQueryLogStore } from "../../../src/query/query-log-store.js";
import { QuestionQueueRepository } from "../../../src/questions/question-queue-repository.js";
import { QuestionRepository } from "../../../src/questions/question-repository.js";
import { SeatRepository } from "../../../src/seats/seat-repository.js";
import { StatsRepository } from "../../../src/stats/stats-repository.js";

const [source, target] = process.argv.slice(2);
if (source === undefined || target === undefined) throw new Error("usage: data-migration-compat.ts <copy.db> <output.json>");

const database = openDatabase(source, { fileMustExist: true });
let now = 1_700_000_000_000;
let nextId = 0;
const clock = () => now;
// 挿入の順と id の順を逆にする (並びが id に頼っていれば食い違う)
const idFactory = () => `row-${String(9999 - ++nextId).padStart(4, "0")}`;
const options = { clock, idFactory };

const categories = new CategoryRepository(database);
await categories.create({ name: "added-by-hand", description: "人が足した語彙 \"引用\" \\ {a,b} NULL" });
database.prepare("DELETE FROM card_categories WHERE name = 'data-privacy'").run();
database.prepare("UPDATE card_categories SET description = '書き換えた説明' WHERE name = 'general'").run();

new EmbeddingModelRegistry(database).activate("old-model", 1024);
new EmbeddingModelRegistry(database).activate("sparse", 1024);
const cache = new EmbeddingCache(database, { clock });
const cachedTexts = ["", "一つ目", "二つ目 😀"];
for (const [index, text] of cachedTexts.entries()) {
  cache.set("sparse", 1024, text, Array.from({ length: 1024 }, (_, axis) => Math.sin(axis + index) / (axis + 1)));
}

new SqliteIngestStateStore(database, clock).set("memory", { mtimeMs: 1234.5678, locator: "日本語/メモ.md" });
const runs = new SqliteIngestRunStore(database, options);
const totals = { filesProcessed: 5, cardsCreated: 3, cardsMerged: 1, skipped: 2 };
const finished = runs.create(["memory", "review"]);
now += 10;
runs.finish(finished.id, totals, "completed-with-errors", 2, { registered: 1, failed: 0 });
const failed = runs.create(["memoria"]);
runs.fail(failed.id, { ...totals, cardsCreated: 0 }, new Error("改行\nと \"引用\""), 0);
now += 10;
const unfinished = runs.create(["session-logs"]);

const failures = new SqliteIngestFailureStore(database, clock);
for (const [locator, mtimeMs, nativeId] of [
  ["a.md", 1_699_999_999_999.123, null],
  ["b\\c\tタブ.md", 1_699_999_999_999, "native/b"],
  ["resolved.md", 1, null],
] as const) {
  failures.record({ source: "memory", locator, mtimeMs, nativeId, runId: finished.id, errorKind: "processing-failed", errorMessage: "理由" });
}
failures.resolve("memory", "resolved.md");

const questions = new QuestionRepository(database, options);
const queue = new QuestionQueueRepository(database, options);
const ask = (index: number, targets: Array<{ kind: "card" | "card-context" | "card-pair" | "query_log" | "category"; id: string }>) =>
  questions.createOpen({
    question: `質問 ${index}`,
    context: "文脈\n{\"a\": [1, null]}",
    category: "review",
    domain: "work",
    visibility: index % 2 === 0 ? "public" : "sensitive",
    gapKind: "low-confidence",
    targets,
  }, 50);
const pair = ask(1, [
  { kind: "card-pair", id: "card-003:card-006" },
  { kind: "card-context", id: "card-006" },
  { kind: "card-context", id: "card-003" },
]);
const answered = ask(2, [{ kind: "card", id: "card-007" }]); // 同じ時刻に作り、id の順だけで並ぶ
now += 10;
const dismissed = ask(3, [{ kind: "category", id: "general" }]);
const discarded = ask(4, [{ kind: "query_log", id: "gone" }]);
const waiting = ask(5, [{ kind: "card", id: "card-009" }]);
queue.markAsked(pair.id, "discord-1");
const answer = queue.recordAnswer({ questionId: answered.id, text: "NULL", answeredVia: "discord", answeredBy: "neco" });
queue.completeAnswer(answer.id, "card-007");
queue.recordAnswer({ questionId: waiting.id, text: "{カード待ち}", answeredVia: "ui" });
queue.dismiss(dismissed.id);
queue.discard(discarded.id, "ended-session");

const feedback = new CardFeedbackRepository(database, options);
for (const [index, rating] of (["good", "poor", "great", "not-in-case"] as const).entries()) {
  feedback.record("card-009", { rating, note: index === 0 ? "メモ" : undefined, source: "test", queryId: index === 1 ? "q" : undefined });
}
// 同じ時刻の評価 (取り込みの前の版の行) は挿入の順の逆に並ぶ
for (const id of ["tie-b", "tie-c", "tie-a"]) {
  database.prepare("INSERT INTO card_feedback(id, card_id, rating, created_at) VALUES (?, 'card-007', 'good', 5)").run(id);
}
for (const id of ["rev-b", "rev-c", "rev-a"]) {
  database.prepare(`INSERT INTO clone_card_revisions(id, card_id, changed_fields, changed_by, changed_at)
    VALUES (?, 'card-007', '["tags", "judgment"]', 'cli', 5)`).run(id);
}

const outcomes = new CardOutcomeRepository(database, { clock });
outcomes.upsert("card-009", { adoptedDecision: "採った判断", actualResult: "結果\r\n2 行", verdict: "match", recordedBy: "neco" }, "cli");
const followups = new OutcomeFollowupRepository(database, { clock });
followups.markAsked("card-009", "discord-2");
followups.markAnswered("card-009");
followups.markAsked("card-007", "discord-3");

const seats = new SeatRepository(database, { clock });
seats.insertProposal("card-009", "quality", 0.1 + 0.2);
seats.insertProposal("card-007", null, 0);
seats.insertProposal("card-008", "pm", 1);
seats.applyDecision("card-009", "confirmed", "architecture", "architecture", "neco");
seats.applyDecision("card-008", "rejected", null, null, "neco");

const outbox = new ElegantiaOutbox(database, clock);
for (const id of ["card-007", "card-008", "card-009"]) outbox.enqueue(id);
outbox.markClassified("card-007", true, 0.9);
outbox.markClassified("card-008", true, 1 / 3);
outbox.markSent("card-008", "elegantia-1");

const queryLog = new SqliteQueryLogStore(database, options);
queryLog.record({ input: { text: "検索 'x' \\", k: 3, domain: "work", categories: ["review", "general"] }, topSimilarity: 1 / 3, resultCount: 3 });
now += 1;
queryLog.record({ input: { text: "0 件", k: 8 }, topSimilarity: null, resultCount: 0 });

const state = new SqliteIngestStateStore(database, clock).get("memory");
const page = { limit: 100, offset: 0 };
writeFileSync(target, JSON.stringify({
  categories: await categories.list(),
  stats: await new StatsRepository(database).get(),
  questions: queue.list(page),
  discardedQuestions: queue.list({ ...page, status: "discarded" }),
  feedback: { "card-007": feedback.recent("card-007"), "card-009": feedback.recent("card-009") },
  runs: [finished, failed, unfinished].map(({ id }) => runs.get(id)),
  state,
  failures: failures.listUnresolved(),
  outcome: outcomes.get("card-009"),
  proposals: seats.listProposals(null, 100, 0),
  outbox: outbox.listPending(100),
  queryLog: queryLog.list(),
  cache: Object.fromEntries(cachedTexts.map((text) => [text, cache.get("sparse", 1024, text)])),
  revisionIds: database
    .prepare<[], { id: string }>("SELECT id FROM clone_card_revisions WHERE card_id = 'card-007' ORDER BY changed_at ASC, rowid ASC")
    .all()
    .map(({ id }) => id),
  // 移す全部の表の件数。どれも 0 でないこと
  counts: Object.fromEntries(
    database
      .prepare<[], { name: string }>(
        `SELECT name FROM sqlite_master WHERE type = 'table' AND name NOT LIKE 'sqlite%'
           AND name NOT LIKE 'clone_vec!_%' ESCAPE '!' AND name <> 'schema_migrations' ORDER BY name`,
      )
      .all()
      .map(({ name }) => [name, database.prepare<[], { n: number }>(`SELECT count(*) AS n FROM "${name}"`).get()!.n]),
  ),
}));
database.close();
