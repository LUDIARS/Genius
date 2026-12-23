// CLI と HTTP クライアントの Node 版と C++ 版の互換 (spec/plan/cpp-port.md の W5b)。
//   npx tsx native/tests/tools/cli-compat.ts <出力先の .json>
// 本物の runCli・GeniusHttpClient・resolveGeniusBaseUrl・loadGoldRecords を、決まった応答を返す fetch で動かし、
// 送った要求・標準出力・終了コード・エラーの文面を書き出す。DB を使うコマンド (reembed など) は入れない (pg_cli_test.cpp が見る)。
// 意図した差 (計画書 4.6 の W5b) に当たる入力は入れない。zod の例外 (文面が JSON の配列) は「断った」ことだけを比べる (error: null)。
import { mkdtempSync, rmSync, writeFileSync } from "node:fs";
import { tmpdir } from "node:os";
import { join } from "node:path";
import { ZodError } from "zod";

import { runCli } from "../../../src/cli.js";
import { resolveGeniusBaseUrl } from "../../../src/client/base-url.js";
import { GeniusHttpClient } from "../../../src/client/genius-http-client.js";
import { toPublicGeniusQueryResult } from "../../../src/client/query-contract.js";
import { loadGoldRecords } from "../../../src/eval/gold-records.js";

const [target] = process.argv.slice(2);
if (target === undefined) throw new Error("usage: cli-compat.ts <output.json>");

const CONFIG = {
  port: 4321,
  dataDir: "./data",
  embedding: { baseUrl: "http://127.0.0.1:11434", model: "bge-m3", dim: 1024, numGpu: 0 },
  distill: { backend: "claude-cli", model: "m", sensitiveCheckModel: "m", ollamaModel: "m" },
  sources: {
    memoryDir: null,
    sessionLogsDir: null,
    channelArchivesDir: null,
    reviewDir: null,
    claudeProjectsDir: null,
    codexSessionsDir: null,
    memoriaBaseUrl: null,
  },
};

interface Reply { status: number; body: string }
interface Call { url: string; method: string; body: string | null }

const messageOf = (error: unknown): string | null =>
  error instanceof ZodError ? null : error instanceof Error ? error.message : String(error);

function fakeFetch(reply: Reply, calls: Call[]): typeof fetch {
  return (async (input: string | URL | Request, init?: RequestInit) => {
    calls.push({
      url: String(input),
      method: init?.method ?? "GET",
      body: typeof init?.body === "string" ? init.body : null,
    });
    return new Response(reply.body, { status: reply.status });
  }) as typeof fetch;
}

const card = {
  id: "01J00000000000000000000000",
  domain: "work",
  visibility: "public",
  category: "tech",
  situation: "状況 \"引用\"\n改行 😀",
  judgment: "judgment",
  rationale: "rationale",
  tags: ["a", "タグ"],
  sourceRef: "memory:fixture#decision",
  sourceTier: 1,
  confidence: 0.9,
  supersededBy: null,
  retiredAt: null,
  createdAt: 1,
  updatedAt: 2,
  score: 0.87,
};
const run = {
  id: "run-1",
  sources: ["memory", "claude-jsonl"],
  status: "completed-with-errors",
  filesProcessed: 3,
  cardsCreated: 2,
  cardsMerged: 0,
  skipped: 1,
  failedDocuments: 1,
  elegantia: { registered: 1, failed: 0 },
  startedAt: 1,
  finishedAt: 2,
  error: null,
  unresolvedFailures: 1,
};
const feedback = { id: "f1", summary: { great: 0, good: 1, poor: 0, notInCase: 0 }, archived: false };
const without = (value: object, ...keys: string[]) =>
  Object.fromEntries(Object.entries(value).filter(([key]) => !keys.includes(key)));
const json = (value: unknown, status = 200): Reply => ({ status, body: JSON.stringify(value) });

const cards = json({ cards: [card, { ...card, category: null, tags: [], visibility: "sensitive" }], tookMs: 1.5 });
const running = json({ status: "running", id: "run-1", extra: true }, 202);
const echo = json({ z: 1, a: ["値", { n: 0.1, "10": null, "2": true }], empty: {}, none: [] });

const cliCases: [string[], Reply][] = [
  [["query", "reversible choice", "--domain", "work"], cards],
  [["query", " 前後の空白 \u3000", "--visibility=sensitive", "-k", "20"], cards],
  [["query", "--categories", " tech ,general,, tech", "--", "--text"], cards],
  [["query", "x", "-k8", "--domain=hobby"], cards],
  [["query", "x", "--k", "100"], cards],
  [["query", "x", "--k=007"], cards],
  [["query", "x", "-k", "101"], cards],
  [["query", "x", "-k", "0"], cards],
  [["query", "x", "-k", "1.5"], cards],
  [["query", "x", "-k", "-3"], cards],
  [["query", "x", "-k"], cards],
  [["query", "x", "-k", "99999999999999999999"], cards],
  [["query", "x", "-k", "８"], cards],
  [["query"], cards],
  [["query", "a", "b"], cards],
  [["query", ""], cards],
  [["query", "  "], cards],
  [["query", "x".repeat(100_001)], cards],
  [["query", "x", "--domain", "private"], cards],
  [["query", "x", "--visibility", "x"], cards],
  [["query", "x", "--categories", " , "], cards],
  [["query", "x", "--categories", "c".repeat(65)], cards],
  [["query", "x", "--categories", Array.from({ length: 33 }, (_, index) => `c${index}`).join(",")], cards],
  [["query", "x", "--unknown"], cards],
  [["query", "x", "-あ"], cards],
  [["query", "x", "--domain"], cards],
  [["query", "x", "--domain", "--visibility"], cards],
  [["query", "x"], json({ error: "secret detail" }, 503)],
  [["query", "x"], { status: 200, body: "<html>" }],
  [["query", "x"], { status: 200, body: "" }],
  [["query", "x"], json({ cards: "wrong", tookMs: 1 })],
  [["query", "x"], json({ cards: [], tookMs: -1 })],
  [["query", "x"], json([])],
  [["query", "x"], json({ cards: [{ ...card, sourceTier: 3, confidence: 2, score: "1", id: "" }], tookMs: 1 })],
  [["query", "x"], json({ cards: [card, { ...card, domain: "x", tags: ["", "b"], retiredAt: 0, createdAt: 1.5 }], tookMs: 1 })],
  [["query", "x"], json({ cards: [without(card, "category", "supersededBy", "situation"), null], tookMs: 1 })],
  [["ingest"], running],
  [["ingest", "--sources", "memory", "--allow-missing"], running],
  [["ingest", "--sources", "claude-jsonl,codex-jsonl", "--tier2"], running],
  [["ingest", "--sources", "claude-jsonl, codex-jsonl,claude-jsonl", "--tier2", "--budget-files", "500"], running],
  [["ingest", "--retry-failed"], running],
  [["ingest", "--retry-failed", "--budget-files", "1"], running],
  [["ingest", "--budget-files", "x"], running],
  [["ingest", "--budget-files", "0"], running],
  [["ingest", "--sources", ","], running],
  [["ingest", "--sources", "memory,unknown"], running],
  [["ingest", "extra"], running],
  [["ingest", "--tier2=yes"], running],
  [["ingest", "-t"], running],
  [["ingest"], json({ error: "x" }, 400)],
  [["ingest"], { status: 202, body: "{" }],
  [["stats"], echo],
  [["stats", "--x"], echo],
  [["stats"], json({ error: "x" }, 500)],
  [["feedback", "card/one two", "good", "--note", " useful ", "--source", "s", "--query-id", "q"], json(feedback, 201)],
  [["feedback", "c", "not-in-case"], json({ archived: true, summary: feedback.summary, id: "f" }, 201)],
  [["feedback", "c"], json(feedback)],
  [["feedback", "c", "bad"], json(feedback)],
  [["feedback", "c", "good", "--note", " "], json(feedback)],
  [["feedback", "x".repeat(65), "good"], json(feedback)],
  [["feedback", "c", "good"], json({ error: "Card not found" }, 404)],
  [["feedback", "c", "good"], json({ ...feedback, summary: { great: -1, good: 1, poor: 0 } })],
  [["feedback", "c", "good"], json({ id: 1, archived: "no" })],
  [["outcome"], echo],
  [["outcome", "set", "カード", "--verdict", " match ", "--adopted", " 採用 ", "--result", "結果", "--by", "km"], echo],
  [["outcome", "set", "c", "--verdict", "unknown", "--adopted", "a", "--result", "r", "--by", "km"], echo],
  [["outcome", "set", "c", "--verdict", "match", "--adopted", " ", "--result", "r", "--by", "km"], echo],
  [["outcome", "set", "c", "--verdict", "match", "--adopted", "a", "--by", "km"], echo],
  [["outcome", "set", "--verdict", "match"], echo],
  [["outcome", "get", "a b/c?d#e%"], echo],
  [["outcome", "get"], echo],
  [["outcome", "get", "a", "b"], echo],
  [["outcome", "get", "a"], json({ error: "x" }, 404)],
  [["outcome", "stats"], echo],
  [["outcome", "stats", "--seat", "team", "--from", "2026-01-01T00:00:00+09:00", "--to", "~!*'()_-. あ&=+"], echo],
  [["outcome", "stats", "--seat", "nobody"], echo],
  [["outcome", "stats", "x"], echo],
  [["outcome", "followup", "x"], echo],
  [["seats"], echo],
  [["seats", "list"], echo],
  [["seats", "list", "--offset", "5", "--status", "proposed", "--limit", "10"], echo],
  [["seats", "list", "--status", "open"], echo],
  [["seats", "confirm", "c", "--by", "km"], echo],
  [["seats", "confirm", "c", "--by", " km ", "--seat", "none"], echo],
  [["seats", "confirm", "c", "--seat", "ad", "--by", "km"], echo],
  [["seats", "confirm", "c", "--seat", "x", "--by", "km"], echo],
  [["seats", "confirm", "c"], echo],
  [["seats", "confirm"], echo],
  [["seats", "reject", "c", "--by", "km"], echo],
  [["seats", "reject", "c", "--by", "km", "--seat", "ad"], echo],
  [["seats", "propose", "--limit", "0"], echo],
  [["reembed"], echo],
  [["reembed", "--model", " "], echo],
  [["categorize"], echo],
  [["categorize", "--missing=1"], echo],
];

const environmentCases: [Record<string, string>, number | null][] = [
  [{ GENIUS_BASE_URL: "http://localhost:5000/" }, null],
  [{ GENIUS_BASE_URL: " HTTP://LocalHost:80 " }, null],
  [{ GENIUS_BASE_URL: "http://[::1]:5000" }, null],
  [{ GENIUS_BASE_URL: "" }, 1],
  [{ GENIUS_BASE_URL: "https://127.0.0.1:4230" }, 1],
  [{ GENIUS_BASE_URL: "ftp://127.0.0.1" }, 1],
  [{ GENIUS_BASE_URL: "http://example.com:4230" }, 1],
  [{ GENIUS_BASE_URL: "http://user:pw@127.0.0.1:4230" }, 1],
  [{ GENIUS_BASE_URL: "http://127.0.0.1:4230/api" }, 1],
  [{ GENIUS_BASE_URL: "http://127.0.0.1:4230?x=1" }, 1],
  [{ GENIUS_BASE_URL: "127.0.0.1:4230" }, 1],
  [{ GENIUS_BASE_URL: "not a url" }, 1],
  [{ GENIUS_PORT: "5001" }, 4321],
  [{ GENIUS_PORT: " 5001 " }, null],
  [{ GENIUS_PORT: "" }, 4321],
  [{ GENIUS_PORT: "0" }, null],
  [{ GENIUS_PORT: "65536" }, null],
  [{ GENIUS_PORT: "99999999999999999999" }, null],
  [{ GENIUS_PORT: "not-a-port" }, null],
  [{ GENIUS_PORT: "-1" }, null],
  [{}, 4321],
  [{}, null],
];

const runCases: Reply[] = [
  json(run),
  json(without(run, "elegantia")),
  json({ ...run, elegantia: null, finishedAt: null, error: "x", startedAt: 1.5 }),
  json(without(run, "failedDocuments")),
  json({ ...run, status: "done", sources: ["x"], elegantia: { registered: 1 } }),
  json({ error: "x" }, 404),
];

const batchCases: Reply[] = [
  json({ results: [{ cards: [card], tookMs: 3 }, { cards: [], tookMs: 4 }] }),
  json({ results: [{ cards: [], tookMs: 1 }] }),
  json({ results: [{ cards: [], tookMs: 1 }, { cards: [{ ...card, judgment: " " }] }] }),
  json({}),
];

const goldCases = [
  '{"query":"first","expectedSourceRefs":["memory:first"]}\n{"query":" second ","expectedSourceRefs":[" a ","b"]}',
  '\r\n{"query":"crlf","expectedSourceRefs":["a"]}\r\n\r\n',
  '{"query":"ok","expectedSourceRefs":["ref"]}\nnot-json\n',
  '{"query":"missing expected refs"}\n',
  '{"query":" ","expectedSourceRefs":[]}',
  '{"query":"q","expectedSourceRefs":["a"," a "]}',
  '{"query":"q","expectedSourceRefs":["a",""]}',
  '{"query":"q","expectedSourceRefs":["a"],"x":1,"y":2}',
  "[]",
  "\n \n",
  "",
];

const directory = mkdtempSync(join(tmpdir(), "genius-cli-compat-"));
try {
  const configPath = join(directory, "genius.config.json");
  writeFileSync(configPath, JSON.stringify(CONFIG), "utf8");

  const cli = [];
  for (const [argv, reply] of cliCases) {
    const calls: Call[] = [];
    let stdout = "";
    const result: { code: number | null; failed: boolean; error: string | null } = { code: null, failed: false, error: null };
    try {
      result.code = await runCli(argv, {
        configPath,
        environment: {},
        fetch: fakeFetch(reply, calls),
        stdout: (text) => { stdout += text; },
      });
    } catch (error) {
      result.failed = true;
      result.error = messageOf(error);
    }
    cli.push({ argv, reply, calls, stdout, ...result });
  }

  const baseUrls = environmentCases.map(([environment, port]) => {
    try {
      return { environment, port, url: resolveGeniusBaseUrl(environment, port ?? undefined), error: null };
    } catch (error) {
      return { environment, port, url: null, error: messageOf(error) };
    }
  });

  const client = async <T>(reply: Reply, body: (http: GeniusHttpClient) => Promise<T>) => {
    const calls: Call[] = [];
    try {
      const value = await body(new GeniusHttpClient({ baseUrl: "http://127.0.0.1:4230", fetch: fakeFetch(reply, calls) }));
      return { reply, calls, result: JSON.stringify(value), error: null };
    } catch (error) {
      return { reply, calls, result: null, error: messageOf(error) };
    }
  };
  const runs = [];
  for (const reply of runCases) runs.push(await client(reply, (http) => http.getIngestRun("run/1")));
  const batches = [];
  for (const reply of batchCases) {
    batches.push(await client(reply, (http) => http.queryMany([{ text: " a ", k: 8 }, { text: "b", domain: "work" }])));
  }
  const publicResults = [];
  for (const reply of [json({ cards: [card], tookMs: 1 }), cards]) {
    publicResults.push(await client(reply, async (http) => toPublicGeniusQueryResult(await http.query({ text: "x" }))));
  }

  const gold = [];
  for (const [index, contents] of goldCases.entries()) {
    const path = join(directory, `gold-${index}.jsonl`);
    writeFileSync(path, contents, "utf8");
    try {
      const loaded = await loadGoldRecords(path);
      gold.push({ contents, records: loaded.kind === "loaded" ? loaded.records : null, error: null });
    } catch (error) {
      gold.push({ contents, records: null, error: messageOf(error) });
    }
  }

  writeFileSync(target, JSON.stringify({ config: CONFIG, cli, baseUrls, runs, batches, publicResults, gold }), "utf8");
} finally {
  rmSync(directory, { recursive: true, force: true });
}
