// HTTP の経路の Node 版と C++ 版の互換 (spec/plan/cpp-port.md の W5)。
//   npx tsx native/tests/tools/api-compat.ts <出力先の .json>
// 本物の createApp を、id で答えの決まる偽の services で動かし、要求ごとに status・本文・services が受けた入力を書き出す。
// 意図した差 (計画書 4.6 の W5a) に当たる要求は入れない。
// C++ 版 (native/tests/api/node_compat_test.cpp) が同じ偽物を ApiApp に入れて比べるので、偽物の答えは両方で同じに保つ:
//   id "missing" は無い、"discarded" は捨てたカード、"conflict" は断られる操作、"broken" は想定外の例外、それ以外は 1 件返す
import { writeFileSync } from "node:fs";

import { createApp } from "../../../src/api/app.js";
import type { ApiServices } from "../../../src/api/contracts.js";
import { CardDiscardedError } from "../../../src/cards/card-discarded-error.js";
import { CategoryExistsError } from "../../../src/categories/category-repository.js";
import type { CloneCard } from "../../../src/domain/card.js";
import { CardFeedbackNotAllowedError, CardNotFoundError } from "../../../src/feedback/feedback-service.js";
import { IngestValidationError } from "../../../src/ingest/ingest-service.js";
import {
  ContradictionWinnerMismatchError,
  ContradictionWinnerRequiredError,
} from "../../../src/questions/question-answer-service.js";
import {
  QuestionAnswerPendingError,
  QuestionDiscardedError,
  QuestionNotFoundError,
  QuestionNotOpenError,
} from "../../../src/questions/question-queue-repository.js";
import type { QuestionQueueEntry } from "../../../src/questions/types.js";
import { SeatDecisionConflictError } from "../../../src/seats/seat-proposal-service.js";
import { CardPromotionRejectedError } from "../../../src/services/card-service.js";

const [target] = process.argv.slice(2);
if (target === undefined) throw new Error("usage: api-compat.ts <output.json>");

let calls: unknown[] = [];
const call = (op: string, input: unknown): void => {
  calls.push({ op, input });
};
const failing = (id: string): void => {
  if (id === "broken") throw new Error("database is locked: secret detail");
};
const requireCard = (id: string): void => {
  failing(id);
  if (id === "missing") throw new CardNotFoundError(id);
  if (id === "discarded") throw new CardDiscardedError(id);
};

// "full" は全部の項目に値があり、ほかは null を取れる項目が null
function cardOf(id: string): CloneCard {
  const full = id === "full";
  return {
    id,
    domain: "work",
    visibility: full ? "sensitive" : "public",
    category: full ? "tech" : null,
    situation: full ? "状況 \"引用\" \\ と\n改行 \u2028 \u0001 😀" : "situation",
    judgment: "judgment",
    rationale: "rationale",
    tags: full ? ["a", "タグ"] : [],
    sourceRef: `manual:${id}`,
    sourceTier: full ? 2 : 1,
    confidence: full ? 0.1 : 1,
    decidedBy: full ? "km" : null,
    supersededBy: full ? "next" : null,
    retiredAt: full ? 1700000000001 : null,
    discardedAt: full ? 1700000000002 : null,
    discardReason: full ? "ended-session" : null,
    createdAt: 1700000000000,
    updatedAt: 1700000000003,
  };
}

const summaryOf = { great: 1, good: 2, poor: 3, notInCase: 4 };
const outcomeOf = (cardId: string) => ({
  cardId,
  adoptedDecision: "採用した",
  actualResult: "結果",
  verdict: "match" as const,
  recordedBy: "km",
  recordedVia: "ui" as const,
  recordedAt: 1700000000004,
});

function questionOf(id: string): QuestionQueueEntry {
  const full = id === "full";
  return {
    id,
    question: "どちら?",
    context: "文脈",
    category: "general",
    domain: "work",
    visibility: "public",
    gapKind: full ? "contradiction" : "low-confidence",
    status: full ? "answered" : "open",
    askedAt: full ? 5 : null,
    answeredAt: full ? 6 : null,
    discordMessageId: full ? "m1" : null,
    createdAt: 4,
    discardedAt: full ? 7 : null,
    discardReason: full ? "ended-session" : null,
    targets: [{ kind: "card", id: "c1" }],
    answers: full
      ? [{ id: "a1", questionId: id, text: "答え", answeredVia: "ui", answeredBy: null, cardId: "c2", createdAt: 6 }]
      : [],
    pairCardIds: full ? ["c1", "c2"] : null,
  };
}

function questionFailure(id: string): void {
  failing(id);
  if (id === "missing") throw new QuestionNotFoundError(id);
  if (id === "conflict") throw new QuestionNotOpenError(id, "dismissed");
  if (id === "discarded") throw new QuestionDiscardedError(id, "ended-session");
  if (id === "pending") throw new QuestionAnswerPendingError(id);
  if (id === "winner") throw new ContradictionWinnerRequiredError(id);
  if (id === "mismatch") throw new ContradictionWinnerMismatchError(id, "c9");
}

let ready = true;
const services: ApiServices = {
  health: {
    get: () => ({ ok: true }),
    ready: async () => ({ ok: ready, model: "bge-m3", cards: 12, ollama: ready, buildStale: false }),
  },
  query: {
    query: async (input) => {
      call("query", [input]);
      return { cards: [{ ...cardOf("full"), score: 0.123456789 }], tookMs: 2 };
    },
    queryMany: async (inputs) => {
      call("query", inputs);
      return inputs.map(() => ({ cards: [{ ...cardOf("full"), score: 0.123456789 }], tookMs: 2 }));
    },
  },
  cards: {
    list: async (input) => {
      call("cards.list", input);
      return ["plain", "full"].map(cardOf);
    },
    get: async (id) => {
      failing(id);
      return id === "missing" ? null : cardOf(id);
    },
    create: async (input) => {
      call("cards.create", input);
      return cardOf("plain");
    },
    patch: async (id, patch, changedBy) => {
      call("cards.patch", { id, patch, changedBy });
      failing(id);
      if (id === "conflict") throw new CardPromotionRejectedError(id);
      return id === "missing" ? null : cardOf(id);
    },
    supersedeChain: async (id) => id === "missing"
      ? null
      : { card: cardOf(id), supersedes: [cardOf("old")], supersededBy: [cardOf("new"), cardOf("newer")] },
  },
  categories: {
    list: async () => [{ name: "general", description: "そのほか", createdAt: 1 }],
    create: async (input) => {
      call("categories.create", input);
      if (input.name === "general") throw new CategoryExistsError(input.name);
      return { ...input, createdAt: 2 };
    },
    findUnknown: async (names) => {
      call("categories.findUnknown", names);
      return names.filter((name) => name.startsWith("nope"));
    },
  },
  ingest: {
    start: (options) => {
      call("ingest.start", options);
      if (options.budgetFiles === 99) throw new IngestValidationError("no source is configured");
      return { ...runOf("run-1"), status: "running" };
    },
    status: (id) => (id === "missing" ? null : runOf(id)),
    unresolvedFailures: (sources) => {
      call("ingest.unresolvedFailures", sources);
      return 3;
    },
  },
  stats: {
    get: async () => ({
      quadrants: { "work:public": 1, "work:sensitive": 2, "hobby:public": 3, "hobby:sensitive": 4 },
      tiers: { "1": 5, "2": 5 },
      lastIngestAt: null,
      superseded: 1,
      retired: 2,
      discarded: 3,
      active: 4,
      total: 10,
      unresolvedIngestFailures: 7,
    }),
    exportPublic: async (category) => {
      call("stats.exportPublic", { category });
      const { decidedBy: _d, supersededBy: _s, retiredAt: _r, discardedAt: _a, discardReason: _e, sourceRef: _f, ...card } =
        cardOf("plain");
      return [{ ...card, visibility: "public" as const }];
    },
  },
  feedback: {
    record: (cardId, input, options) => {
      call("feedback.record", { cardId, input, options });
      requireCard(cardId);
      if (cardId === "conflict") throw new CardFeedbackNotAllowedError(cardId);
      return {
        entry: { id: "f1", cardId, rating: input.rating, queryId: null, source: null, note: null, createdAt: 1 },
        summary: summaryOf,
        archived: true,
      };
    },
    summary: (cardId) => {
      requireCardForView(cardId);
      return cardId === "plain" ? { great: 0, good: 0, poor: 0, notInCase: 0 } : summaryOf;
    },
    summaries: (cardIds) => new Map(cardIds.filter((id) => id !== "plain").map((id) => [id, summaryOf])),
    recent: (cardId, limit) => {
      call("feedback.recent", { cardId, limit });
      return [
        { id: "f2", cardId, rating: "not-in-case", queryId: "q", source: "s", note: "覚え書き", createdAt: 2 },
        { id: "f1", cardId, rating: "great", queryId: null, source: null, note: null, createdAt: 1 },
      ];
    },
    isArchivedByFeedback: () => false,
  },
  outcome: {
    record: (cardId, input, via) => {
      call("outcome.record", { cardId, input, via });
      requireCard(cardId);
      return outcomeOf(cardId);
    },
    get: (cardId) => {
      requireCardForView(cardId);
      return cardId === "plain" ? null : outcomeOf(cardId);
    },
    getMany: (cardIds) => new Map(cardIds.filter((id) => id !== "plain").map((id) => [id, outcomeOf(id)])),
    stats: (query) => {
      call("outcome.stats", query);
      if (query.from !== null && query.to !== null && query.from > query.to) throw new RangeError("from must not be after to");
      const tally = { total: 3, match: 1, mismatch: 2, matchRate: 1 / 3 };
      return { ...query, ...tally, bySeat: [{ seat: "pm", ...tally }, { seat: null, ...tally, total: 0, matchRate: null }] };
    },
  },
  seats: {
    generate: async (limit) => {
      call("seats.generate", limit);
      return { scanned: 3, proposed: 2, failed: 1 };
    },
    list: (status, limit, offset) => {
      call("seats.list", { status, limit, offset });
      return [seatOf("plain", false), seatOf("full", true)];
    },
    decide: (cardId, decision) => {
      call("seats.decide", { cardId, decision });
      requireCard(cardId);
      if (cardId === "conflict") throw new SeatDecisionConflictError(`Seat proposal is already confirmed: ${cardId}`);
      return seatOf(cardId, true);
    },
    coverage: () => ({ activeCards: 9, seated: 1, confirmedNoSeat: 2, pendingProposals: 3 }),
    seatsOf: (cardIds) => new Map(cardIds.filter((id) => id !== "plain").map((id) => [id, "pm" as const])),
  },
  questions: {
    list: async (input) => {
      call("questions.list", input);
      return [questionOf("plain"), questionOf("full")];
    },
    get: async (id) => (id === "missing" ? null : questionOf(id)),
    answer: async (input) => {
      call("questions.answer", input);
      questionFailure(input.questionId);
      const question = questionOf("full");
      return { question, answer: question.answers[0]!, card: cardOf("plain"), supersededCardId: null };
    },
    dismiss: async (id) => {
      call("questions.dismiss", id);
      questionFailure(id);
      return { ...questionOf("plain"), status: "dismissed" };
    },
  },
};

function requireCardForView(id: string): void {
  failing(id);
  if (id === "missing") throw new CardNotFoundError(id);
}

function runOf(id: string) {
  const full = id === "full";
  return {
    id,
    sources: ["memory" as const, "review" as const],
    status: full ? ("failed" as const) : ("completed" as const),
    filesProcessed: 1,
    cardsCreated: 2,
    cardsMerged: 3,
    skipped: 4,
    failedDocuments: 5,
    elegantia: full ? { registered: 1, failed: 2 } : null,
    startedAt: 10,
    finishedAt: full ? 11 : null,
    error: full ? "止まった" : null,
  };
}

function seatOf(cardId: string, decided: boolean) {
  return {
    cardId,
    proposedSeat: decided ? ("pm" as const) : null,
    confidence: 0.5,
    status: decided ? ("confirmed" as const) : ("proposed" as const),
    decidedSeat: decided ? ("po" as const) : null,
    decidedBy: decided ? "km" : null,
    decidedAt: decided ? 8 : null,
    createdAt: 7,
  };
}

interface Case {
  method: string;
  url: string;
  origin?: string;
  // 省略 = application/json (本文のある要求)、null = 見出しなし
  contentType?: string | null;
  body?: string;
  // 本文の後ろに足す空白の数 (上限の検査用。書き出しを小さく保つ)
  padding?: number;
}

const cases: Case[] = [];
const get = (...urls: string[]): void => urls.forEach((url) => cases.push({ method: "GET", url }));
const send = (method: string, url: string, ...bodies: unknown[]): void =>
  bodies.forEach((body) => cases.push({ method, url, body: JSON.stringify(body) }));
const raw = (method: string, url: string, ...bodies: string[]): void =>
  bodies.forEach((body) => cases.push({ method, url, body }));

const api = "/api/clone";

// 入口: Origin・Content-Type・上限・経路の形
for (const origin of ["http://127.0.0.1:5173", "http://localhost", "https://localhost:1", "http://[::1]:80", "https://allowed.example",
  "https://evil.example", "null", "", "http://127.0.0.1.evil.example", "http://127.0.0.1:5173/", "HTTP://LOCALHOST"]) {
  cases.push({ method: "GET", url: "/healthz", origin });
}
for (const contentType of [null, "application/json; charset=utf-8", "APPLICATION/JSON", " application/json ;x", "text/plain",
  "application/x-www-form-urlencoded", "application/jsonp", "application/problem+json", ""]) {
  cases.push({ method: "POST", url: `${api}/categories`, contentType, body: `{"name":"a","description":"b"}` });
}
cases.push({ method: "POST", url: `${api}/questions/plain/dismiss`, contentType: null });
cases.push({ method: "POST", url: `${api}/questions/plain/dismiss` });
cases.push({ method: "PATCH", url: `${api}/cards/plain`, contentType: "text/plain", body: "{}" });
cases.push({ method: "PUT", url: `${api}/cards/plain/outcome`, contentType: "text/plain", body: "{}" });
cases.push({ method: "DELETE", url: `${api}/cards/plain` });
cases.push({ method: "POST", url: `${api}/nothing`, contentType: "text/plain", body: "{}" });
cases.push({ method: "POST", url: `${api}/categories`, body: `{"name":"a","description":"b"}`, padding: 512 * 1024 - 31 });
cases.push({ method: "POST", url: `${api}/categories`, body: `{"name":"a","description":"b"}`, padding: 512 * 1024 - 30 });
cases.push({ method: "POST", url: `${api}/categories`, body: `{"name":"a","description":"b"}`, padding: 512 * 1024 - 29 });
cases.push({ method: "HEAD", url: "/healthz" }, { method: "HEAD", url: `${api}/cards/missing` }, { method: "HEAD", url: "/nothing" });
get("/", "/healthz", "/healthz/", "/readyz", "//healthz", "/HEALTHZ", "/api/clone/nothing", `${api}/cards/`, `${api}/cards/a/b`,
  `${api}/cards/%E3%81%82`, `${api}/cards/a%2Fb`, `${api}/cards/%`, `${api}/cards/a%20b`, `${api}/cards/a+b`, `${api}/%63ards`,
  `${api}/cards/broken`, `${api}/cards/missing/supersede-chain`, `${api}/cards/full/supersede-chain`, `${api}/cards/plain`,
  `${api}/cards/full`, `${api}/cards/missing`, `${api}/categories`, `${api}/stats`);

// 本文の読み
raw("POST", `${api}/categories`, "", "{", "null", "[]", "1", "\"x\"", "{} x", "\uFEFF{}", `{"name":"a","name":"b","description":"c"}`,
  `{"__proto__":1,"name":"a","description":"b"}`, `{"name":"a","description":"b","constructor":1}`);

// カテゴリ
send("POST", `${api}/categories`, {}, { name: " x ", description: " y " }, { name: "", description: "  " }, { name: 1, description: null },
  { name: ["a"], description: [] }, { name: {}, description: true }, { name: "a".repeat(64), description: "b".repeat(500) },
  { name: "あ".repeat(65), description: "😀".repeat(251) }, { name: "general", description: "b" },
  { name: "a", description: "b", extra: 1, "日本": 2 }, { extra: 1 });

// 検索
const longText = "x".repeat(100_000);
send("POST", `${api}/query`, { text: "t" }, { text: ` ${longText} ` }, { text: `${longText}y` }, {}, [], { text: "t", k: 0 },
  { text: "t", k: 101 }, { text: "t", k: 1.5 }, { text: "t", k: "3" }, { text: "t", k: 1e300 }, { text: "t", k: -1e300 }, { text: "t", k: null },
  { text: "t", domain: "play", visibility: null }, { text: " t ", domain: "work", visibility: "public", categories: ["a", " a ", "b"], k: 100 },
  { text: "t", categories: [] }, { text: "t", categories: "" }, { text: "t", categories: "abc" }, { text: "t", categories: "c".repeat(33) },
  { text: "t", categories: {} }, { text: "t", categories: ["", 1, "x".repeat(65)] },
  { text: "t", categories: new Array(33).fill("a") }, { text: "t", categories: [...new Array(33).fill("a"), 1] },
  { text: "t", categories: ["nope1", "ok", "nope2", "nope1"] }, { text: "t", query: "x", limit: 1 });
raw("POST", `${api}/query`, `{"text":"t","k":1e400}`, `{"text":"t","k":-0}`, `{"text":"t","k":8.0}`);
send("POST", `${api}/query-batch`, { queries: [{ text: "a" }, { text: "b", categories: ["x"], k: 2 }, { text: "c", categories: ["y", "x"] }] },
  {}, { queries: [] }, { queries: [{}] , z: 1 }, { queries: new Array(51).fill({ text: "a" }) }, { queries: [{ text: "a", categories: ["nope"] }] },
  { queries: ["a", null] });

// カードの一覧
const list = `${api}/cards`;
get(list, `${list}?domain=work&visibility=sensitive&category=tech&tag=a&q=b&limit=500&offset=3&includeSuperseded=true&includeRetired=true&includeDiscarded=false&sort=confidence&order=asc`,
  `${list}?limit=1&limit=2`, `${list}?limit=`, `${list}?limit=abc`, `${list}?limit=1.5`, `${list}?limit=1e2`, `${list}?limit=0x10`, `${list}?limit=%205%20`,
  `${list}?limit=0`, `${list}?limit=501`, `${list}?limit=-1&offset=-1`, `${list}?offset=9007199254740993`, `${list}?offset=Infinity`,
  `${list}?includeSuperseded=1&includeRetired=TRUE&includeDiscarded=`, `${list}?sort=id&order=up`, `${list}?domain=&visibility=x`,
  `${list}?q=%20`, `${list}?q=a+b`, `${list}?q=%E3%81%82`, `${list}?q=%zz`, `${list}?q=100%`, `${list}?q=${"x".repeat(300)}`, `${list}?q`, `${list}?&&q=1&`,
  `${list}?=x`, `${list}?category=nope`, `${list}?category=${"c".repeat(65)}&tag=${"t".repeat(129)}`, `${list}?unknown=1&other=2`, `${list}?q=a=b`,
  `${list}?%71=x`, `${list}?limit=5#frag`);

// カードの追加と変更
const base = { domain: "work", visibility: "public", situation: "s", judgment: "j", rationale: "r", confidence: 0.5 };
send("POST", list, base, { ...base, category: null, tags: [" a ", "a"], sourceRef: " ref ", sourceTier: 2 }, { ...base, category: "tech" },
  { ...base, category: "nope" }, {}, { ...base, confidence: 1.1 }, { ...base, confidence: -0.1 }, { ...base, confidence: "1" },
  { ...base, sourceTier: 3 }, { ...base, sourceTier: "1" }, { ...base, sourceTier: null }, { ...base, sourceRef: "" },
  { ...base, sourceRef: "r".repeat(2001) }, { ...base, tags: new Array(33).fill("t") }, { ...base, tags: ["", "t".repeat(129), 3] },
  { ...base, tags: null }, { ...base, situation: "s".repeat(16385), judgment: " ", rationale: 1 }, { ...base, decidedBy: "km", id: "x" });
send("PATCH", `${list}/plain`, {}, { changedBy: "ui" }, { changedBy: "discord" }, { retired: true }, { retired: false, changedBy: "cli" },
  { retired: "true" }, { category: null, supersededBy: null }, { category: " tech ", supersededBy: " x " }, { category: "nope" }, { category: "" },
  { domain: "hobby", visibility: "sensitive", situation: " s ", judgment: "j", rationale: "r", tags: [], confidence: 0 },
  { supersededBy: "" }, { extra: 1 }, { situation: "", changedBy: "zz" }, { confidence: 2 }, { tags: [""] }, []);
for (const id of ["missing", "conflict", "broken"]) send("PATCH", `${list}/${id}`, { retired: true });

// 評価
send("POST", `${list}/plain/feedback`, { rating: "great" },
  { cardId: "other", rating: "not-in-case", queryId: " q ", source: "s", note: " n ", publicOnly: true }, {}, { rating: "bad" },
  { rating: "good", publicOnly: false }, { rating: "good", publicOnly: null }, { rating: "good", cardId: "" }, { rating: "good", queryId: "q".repeat(65) },
  { rating: "good", source: "s".repeat(257), note: "n".repeat(4097) }, { rating: "good", stars: 5 });
for (const id of ["missing", "discarded", "conflict", "broken"]) send("POST", `${list}/${id}/feedback`, { rating: "poor" });
get(`${list}/plain/feedback`, `${list}/full/feedback`, `${list}/missing/feedback`, `${list}/broken/feedback`);

// outcome と一致率
const outcome = { adoptedDecision: " a ", actualResult: "r", verdict: "match", recordedBy: "km" };
send("PUT", `${list}/plain/outcome`, outcome, { ...outcome, via: "cli" }, { ...outcome, via: "discord" }, {}, { ...outcome, verdict: "maybe" },
  { ...outcome, recordedBy: "k".repeat(65), adoptedDecision: "" }, { ...outcome, recordedAt: 1 });
for (const id of ["missing", "discarded", "broken"]) send("PUT", `${list}/${id}/outcome`, outcome);
get(`${list}/plain/outcome`, `${list}/full/outcome`, `${list}/missing/outcome`);
const outcomeStats = `${api}/stats/outcome`;
get(outcomeStats, `${outcomeStats}?seat=pm&from=1&to=2026-01-02`, `${outcomeStats}?seat=none`, `${outcomeStats}?from=2026-01-01T00:00:00Z&to=1`,
  `${outcomeStats}?from=2026-01-01T09:30:00%2B09:00`, `${outcomeStats}?from=soon&to=never`, `${outcomeStats}?from=`,
  `${outcomeStats}?from=99999999999999999999`, `${outcomeStats}?from=1969-12-31`, `${outcomeStats}?from=%20007%20`, `${outcomeStats}?days=3`);

// 席
const seats = `${api}/seat-proposals`;
get(seats, `${seats}?status=proposed&limit=500&offset=1`, `${seats}?status=open`, `${seats}?limit=501&offset=x`, `${seats}?seat=pm`);
send("POST", `${seats}/generate`, {}, { limit: 50 }, { limit: 51 }, { limit: 0 }, { limit: "5" }, { max: 1 }, null);
send("POST", `${seats}/plain/decision`, { action: "confirm", decidedBy: " km " }, { action: "confirm", seat: null, decidedBy: "km" },
  { action: "confirm", seat: "po", decidedBy: "km" }, { action: "reject", decidedBy: "km" }, { action: "reject", seat: "po", decidedBy: "km" },
  { action: "confirm", seat: "none", decidedBy: "", note: 1 }, { action: "maybe" }, {}, [], null, { action: null, decidedBy: "km" });
for (const id of ["missing", "discarded", "conflict", "broken"]) send("POST", `${seats}/${id}/decision`, { action: "reject", decidedBy: "km" });

// 取り込み
const run = `${api}/ingest/run`;
send("POST", run, {}, { sources: ["memory", "review"], allowMissing: true }, { sources: ["claude-jsonl"] }, { sources: ["memory", "codex-jsonl", "claude-jsonl"] },
  { sources: ["claude-jsonl"], tier2: true, budgetFiles: 5 }, { tier2: true, budgetFiles: 99 }, { budgetFiles: 5 }, { budgetFiles: 0 }, { budgetFiles: -1, tier2: true },
  { budgetFiles: 1.5 }, { budgetFiles: 1e20, tier2: true }, { retryFailed: true }, { retryFailed: true, budgetFiles: 5 }, { sources: [] }, { sources: ["slack"] }, { sources: "memory" },
  { sources: "" }, { tier2: "yes", allowMissing: 1, retryFailed: null }, { force: true, budgetFiles: 5 }, { sources: ["claude-jsonl"], force: true });
get(`${api}/ingest/runs/plain`, `${api}/ingest/runs/full`, `${api}/ingest/runs/missing`);

// 書き出し
// 知らない項目は、C++ 版だけが 400 で断る (app_test が見る)
get(`${api}/export`, `${api}/export?visibility=public`, `${api}/export?visibility=sensitive`, `${api}/export?visibility=public&category=tech`,
  `${api}/export?visibility=public&category=nope`, `${api}/export?visibility=public&category=`,
  `${api}/export?visibility=public&visibility=sensitive`);

// 質問
const questions = `${api}/questions`;
get(questions, `${questions}?status=discarded&limit=200&offset=2`, `${questions}?status=closed&limit=201`, `${questions}?q=1`, `${questions}/plain`, `${questions}/full`,
  `${questions}/missing`);
send("POST", `${questions}/plain/answer`, { text: " 答え " }, { text: "a", winnerCardId: " c1 " }, {}, { text: "a".repeat(16385), winnerCardId: "" },
  { text: "a", winnerCardId: null }, { text: "a", answeredBy: "km" });
for (const id of ["missing", "conflict", "discarded", "pending", "winner", "mismatch", "broken"]) {
  send("POST", `${questions}/${id}/answer`, { text: "a" });
  send("POST", `${questions}/${id}/dismiss`, {});
}

process.stderr.write = () => true; // 想定外の例外の記録 (500 の分)
console.error = () => {};
const app = createApp(services, { allowedOrigins: ["https://allowed.example"] });

async function run1(item: Case) {
  calls = [];
  const headers: Record<string, string> = {};
  if (item.origin !== undefined) headers["origin"] = item.origin;
  if (item.contentType !== undefined && item.contentType !== null) headers["content-type"] = item.contentType;
  if (item.contentType === undefined && !["GET", "HEAD", "DELETE"].includes(item.method)) headers["content-type"] = "application/json";
  const body = item.body === undefined ? undefined : Buffer.from(item.body + " ".repeat(item.padding ?? 0), "utf8");
  const response = await app.request(new Request(`http://127.0.0.1${item.url}`, {
    method: item.method,
    headers,
    ...(body === undefined ? {} : { body }),
  }));
  return {
    ...item,
    headers,
    // 見出しは Request が整えた値 (前後の空白が落ちる) を渡す
    sentContentType: new Headers(headers).get("content-type"),
    path: new URL(`http://127.0.0.1${item.url}`).pathname,
    query: new URL(`http://127.0.0.1${item.url}`).search.slice(1),
    status: response.status,
    responseType: response.headers.get("content-type"),
    response: await response.text(),
    calls,
  };
}

const results = [];
for (const item of cases) results.push(await run1(item));
ready = false;
results.push({ ...(await run1({ method: "GET", url: "/readyz" })), notReady: true });
writeFileSync(target, JSON.stringify({ cases: results }));
