// カードの service・検索・重複の検出・統計・書き出しの Node 版と C++ 版の互換 (spec/plan/cpp-port.md の W4b-4)。
//   npx tsx native/tests/tools/services-compat.ts <出力先の .json> [<DB の写しの .db>]
//   2 つ目を付けると、手順を終えた DB を写す (データの移行のテスト data-migration-compat.ts が続きを足す)。
// 本物の CardService・QueryService・SqliteQueryVectorPort・SqliteDistillationCardGateway・StatsRepository を SQLite の上で
// 1 本の手順で動かし、手順と 1 手ごとの結果 (か失敗の文面) を書き出す。C++ 版 (native/tests/services/node_compat_test.cpp) が
// 同じ手順を PostgreSQL の上で動かして比べる。id は連番、時計は手順の番号 × 1000、埋め込みは文ごとに決めた疎なベクトル。
import { rmSync, writeFileSync } from "node:fs";

import { CardRepository } from "../../../src/cards/card-repository.js";
import { openDatabase } from "../../../src/db/database.js";
import { runMigrations } from "../../../src/db/migrate.js";
import { cardEmbeddingText, type CardPatch, type CreateCardInput, type DistilledCard } from "../../../src/domain/card.js";
import type { EmbeddingClient } from "../../../src/embedding/types.js";
import { VectorStore } from "../../../src/embedding/vector-store.js";
import { QueryService } from "../../../src/query/query-service.js";
import { CardService } from "../../../src/services/card-service.js";
import { SqliteDistillationCardGateway } from "../../../src/services/distillation-card-gateway.js";
import { SqliteQueryVectorPort } from "../../../src/services/query-vector-port.js";
import { StatsRepository } from "../../../src/stats/stats-repository.js";

const [target, copy] = process.argv.slice(2);
if (target === undefined) throw new Error("usage: services-compat.ts <output.json> [<copy.db>]");

const DIMENSION = 1024;
type Sparse = Array<[number, number]>;
const embeddings: Record<string, Sparse> = {};

// 文から決まる疎なベクトル (FNV-1a)。同じ topic の文は近くに置く
function sparseFor(text: string): Sparse {
  let hash = 0x811c9dc5;
  for (const byte of Buffer.from(text, "utf8")) hash = Math.imul(hash ^ byte, 0x01000193) >>> 0;
  const topic = /topic-(\d+)/.exec(text)?.[1] ?? "0";
  return [
    [Number(topic), 1],
    [100 + (hash % 800), ((hash >>> 10) % 1000) / 1000],
    [1000 + (hash % 20), -((hash >>> 5) % 500) / 1000],
  ];
}

const embedder: EmbeddingClient = {
  model: "sparse",
  dimension: DIMENSION,
  assertReady: async () => {},
  embed: async (texts) =>
    texts.map((text) => {
      const sparse = (embeddings[text] ??= sparseFor(text));
      const vector = new Array<number>(DIMENSION).fill(0);
      for (const [axis, value] of sparse) vector[axis] = value;
      return vector;
    }),
};

// "secret" を含む public のカードを sensitive に落とす
const gate = {
  check: async (card: DistilledCard): Promise<DistilledCard> =>
    card.visibility === "public" && `${card.situation}${card.judgment}`.includes("secret")
      ? { ...card, visibility: "sensitive" }
      : card,
};

const database = openDatabase(":memory:");
runMigrations(database);
let step = 0;
let nextId = 0;
const cards = new CardRepository(database, {
  idFactory: () => `card-${String(++nextId).padStart(3, "0")}`,
  clock: () => step * 1000,
});
const service = new CardService(database, cards, embedder, new VectorStore(database, DIMENSION), gate);
const gateway = new SqliteDistillationCardGateway(database, embedder, service);
const queries = new QueryService({ embedder, vectors: new SqliteQueryVectorPort(database, DIMENSION), clock: () => 0 });
const stats = new StatsRepository(database);

const listDefaults = {
  limit: 50,
  offset: 0,
  includeSuperseded: false,
  includeRetired: false,
  includeDiscarded: false,
  sort: "createdAt" as const,
  order: "desc" as const,
};

const steps: Array<{ op: string; args: unknown; outcome: unknown }> = [];
async function run(op: string, args: Record<string, unknown>, body: () => unknown): Promise<void> {
  step += 1;
  let outcome: unknown;
  try {
    outcome = { value: (await body()) ?? null };
  } catch (error) {
    outcome = { error: (error as Error).message };
  }
  steps.push({ op, args, outcome });
}
const save = (input: CreateCardInput) => run("save", { input }, () => service.saveWithEmbedding(input));
const replace = (input: CreateCardInput, id: string) =>
  run("replace", { input, id }, () => service.replaceCheckedWithEmbedding(input, id));
const patch = (id: string, value: CardPatch, by: "ui" | "api" | "cli") =>
  run("patch", { id, patch: value, by }, () => service.patch(id, value, by));
const mark = (id: string, replacement: string) =>
  run("mark", { id, replacement }, () => service.markSuperseded(id, replacement));
const list = (filters: Record<string, unknown> = {}) =>
  run("list", { filters: { ...listDefaults, ...filters } }, () =>
    service.list({ ...listDefaults, ...filters } as Parameters<CardService["list"]>[0]));
const query = (...inputs: Array<Parameters<QueryService["query"]>[0]>) =>
  run("query", { inputs }, async () =>
    (await queries.queryMany(inputs)).map((result) =>
      result.cards.map((card) => ({ id: card.id, score: card.score }))));
const duplicate = (card: DistilledCard, threshold: number) =>
  run("duplicate", { card, threshold }, async () => (await gateway.findDuplicate(card, threshold))?.id);
const exportPublic = (category?: string) =>
  run("export", category === undefined ? {} : { category }, () => stats.exportPublic(category));
const revisions = (id: string) =>
  run("revisions", { id }, () =>
    service.listRevisions(id).map(({ changedFields, changedBy }) => ({ changedFields, changedBy })));
const chain = (id: string) =>
  run("chain", { id }, async () => {
    const found = await service.supersedeChain(id);
    return found === null
      ? null
      : {
          card: found.card.id,
          supersedes: found.supersedes.map((card) => card.id),
          supersededBy: found.supersededBy.map((card) => card.id),
        };
  });
const snapshot = () => run("stats", {}, () => stats.get());

function input(index: number, overrides: Partial<CreateCardInput> = {}): CreateCardInput {
  return {
    domain: index % 3 === 0 ? "hobby" : "work",
    visibility: index % 2 === 0 ? "public" : "sensitive",
    category: [null, "review", "workflow", "general"][index % 4]!,
    situation: `topic-${index % 5} の場面 ${index} 😀`,
    judgment: `判断 ${index}: 100% _明示_ する`,
    rationale: `理由\n${index}`,
    tags: index % 2 === 0 ? ["偶数", `t${index}`] : [],
    confidence: (index % 10) / 10,
    sourceRef: `memory:file-${index}.md#1`,
    sourceTier: index % 4 === 0 ? 2 : 1,
    ...overrides,
  };
}
const distilled = ({ sourceRef: _r, sourceTier: _t, decidedBy: _d, discardReason: _x, ...card }: CreateCardInput): DistilledCard => card;

await snapshot();
await exportPublic();
await query({ text: "topic-1 何も無い", k: 3 });
for (let index = 1; index <= 24; index += 1) await save(input(index));
await save(input(3)); // 同じ出典は足さない
await save(input(30, { situation: "  前後の空白 topic-2  ", tags: [" a ", "b"], decidedBy: "neco" }));
await save(input(32, { judgment: "secret を含む" })); // gate が sensitive に落とす
await save(input(33, { discardReason: "ended-session" }));
await save(input(34, { situation: " " }));
await save(input(35, { category: "Not A Slug" }));
await list();
await list();
await list({ domain: "work", visibility: "public", limit: 3, offset: 1, sort: "confidence", order: "asc" });
await list({ q: "100% _", category: "review" });
await list({ q: "😀", tag: "偶数", limit: 4 });
await list({ includeDiscarded: true, limit: 2 });

await replace(input(40), "card-002");
await replace(input(40), "card-004"); // 既にある置き換え先へつなぐだけ
await replace(input(41), "card-002"); // もう置き換え済み
await replace(input(42), "missing");
await replace(input(40), "card-027"); // 番号の先頭の一致で別のカードを拾わない
await mark("card-005", "card-006");
await mark("card-005", "card-006");
await mark("card-005", "card-007");
await mark("card-006", "card-005"); // 循環
await mark("card-008", "card-008");
await mark("card-001", "missing");
await chain("card-006");
await chain("card-002");
await chain("missing");

await patch("card-010", { retired: true }, "ui");
await patch("card-010", { retired: true }, "ui");
await patch("card-010", { retired: false, judgment: "別の判断" }, "api");
await patch("card-011", { visibility: "public" }, "ui");
await patch("card-013", { visibility: "public", judgment: "secret" }, "ui"); // 昇格を断る
await patch("card-012", { judgment: "secret" }, "ui"); // public のまま本文が変わって sensitive に落ちる
await patch("card-014", { visibility: "sensitive" }, "cli");
await patch("card-015", { confidence: 0.25 }, "ui");
await patch("card-015", { tags: ["x", "x"], category: null }, "ui");
await patch("card-016", { supersededBy: "card-018" }, "api");
await patch("card-016", { supersededBy: null }, "api");
await patch("card-016", { situation: "" }, "api");
await patch("card-016", { category: "no-such-category" }, "api");
await patch("missing", { retired: true }, "ui");
await patch("card-020", { retired: true }, "ui");
for (const id of ["card-010", "card-011", "card-012", "card-013", "card-015", "card-016", "missing"]) await revisions(id);

await query({ text: "topic-1 を探す", k: 5 });
await query({ text: "topic-2 を探す", k: 8, domain: "work" }, { text: "topic-3", k: 2, visibility: "public" }, { text: "topic-4 x", k: 100, categories: ["review", "general"] });
await query({ text: "topic-0", k: 4, domain: "hobby", visibility: "sensitive", categories: ["review"] });
await query({ text: "　", k: 4 });
await query({ text: "a", k: 0 });
await query({ text: "a", k: 1, categories: [] });
for (const index of [1, 2, 9, 12, 20, 33]) await duplicate(distilled(input(index)), 0.9);
await duplicate(distilled(input(7, { visibility: "public" })), 0.2);
// 1 ちょうどは比べない: 同じベクトルの距離が sqlite-vec では丸めで -1e-8 になりうるが、pgvector は 0 に詰める
await duplicate(distilled(input(7)), 0.9999);
await duplicate(distilled(input(7)), 1.1);
await snapshot();
await exportPublic();
await exportPublic("review");
await exportPublic("no-such-category");
await exportPublic(" ");
await list({ includeSuperseded: true, includeRetired: true, includeDiscarded: true, limit: 100 });

// 手順に出た文だけでなく、C++ 版が自分で符号化する文も引けるように、保存されたカードの本文の分も入れておく
for (const card of cards.list({ includeSuperseded: true, includeRetired: true, includeDiscarded: true, limit: 1000 })) {
  embeddings[cardEmbeddingText(card)] ??= sparseFor(cardEmbeddingText(card));
}
writeFileSync(target, JSON.stringify({ embeddings, steps }));
if (copy !== undefined) {
  for (const suffix of ["", "-wal", "-shm"]) rmSync(`${copy}${suffix}`, { force: true });
  database.prepare("VACUUM INTO ?").run(copy);
}
