// MCP の Node 版 (SDK 1.29 の McpServer) と C++ 版の互換 (spec/plan/cpp-port.md の W5c)。
//   npx tsx native/tests/tools/mcp-compat.ts <出力先の .json>
// 本物の createGeniusMcpServer を StdioServerTransport で動かし、決まった応答を返す fetch の上で、送った行と返った行を書き出す。
// 応答の順は決まらないので id で引く。zod の例外の文面 (JSON の配列) は比べない (C++ 版の文面は場所と理由の 1 行)。
import { PassThrough } from "node:stream";
import { writeFileSync } from "node:fs";
import { StdioServerTransport } from "@modelcontextprotocol/sdk/server/stdio.js";

import { GeniusHttpClient } from "../../../src/client/genius-http-client.js";
import { createGeniusMcpServer } from "../../../src/mcp/create-server.js";

const [target] = process.argv.slice(2);
if (target === undefined) throw new Error("usage: mcp-compat.ts <output.json>");

const card = {
  id: "card-1",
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
const feedback = { id: "f1", summary: { great: 0, good: 1, poor: 0, notInCase: 0 }, archived: false };

// 本文 (の一部) → 応答。C++ 版のテストも同じ表を使う
const replies: { match: string; status: number; body: string }[] = [
  { match: "\"unavailable\"", status: 503, body: "sensitive backend response detail" },
  { match: "\"broken\"", status: 200, body: "<html>" },
  { match: "\"private\"", status: 200, body: JSON.stringify({ cards: [{ ...card, visibility: "sensitive" }], tookMs: 1 }) },
  { match: "\"rating\":\"poor\"", status: 404, body: JSON.stringify({ error: "Card not found" }) },
  { match: "\"rating\"", status: 201, body: JSON.stringify(feedback) },
  { match: "", status: 200, body: JSON.stringify({ cards: [card, { ...card, category: null, tags: [] }], tookMs: 9.5 }) },
];

const initialize = (id: number, protocolVersion: unknown) => ({
  jsonrpc: "2.0",
  id,
  method: "initialize",
  params: { protocolVersion, capabilities: { roots: {} }, clientInfo: { name: "t", version: "1" } },
});
const call = (id: number | string, name: unknown, args?: unknown, extra: object = {}) => ({
  jsonrpc: "2.0",
  id,
  method: "tools/call",
  params: { name, ...(args === undefined ? {} : { arguments: args }), ...extra },
});

const lines: string[] = [
  initialize(1, "2025-06-18"),
  { jsonrpc: "2.0", method: "notifications/initialized" },
  { jsonrpc: "2.0", id: 2, method: "tools/list" },
  { jsonrpc: "2.0", id: "three", method: "ping" },
  { jsonrpc: "2.0", id: 4, method: "tools/list", params: { cursor: "x" } },
  initialize(5, "2025-11-25"),
  initialize(6, "2024-10-07"),
  initialize(7, "1999-01-01"),
  initialize(8, 1),
  { jsonrpc: "2.0", id: 9, method: "initialize" },
  { jsonrpc: "2.0", id: 10, method: "resources/list" },
  { jsonrpc: "2.0", id: 11, method: "logging/setLevel", params: { level: "info" } },
  { jsonrpc: "2.0", id: 12, method: "nope" },
  { jsonrpc: "2.0", id: 13, method: "tools/call", params: {} },
  { jsonrpc: "2.0", id: 14, method: "tools/call", params: { name: "genius_query", arguments: "x" } },
  call(20, "genius_query", { text: " What should I choose? ", domain: "work", k: 8, categories: [" tech "] }),
  call(21, "genius_query", { text: "a", visibility: "public" }),
  call(22, "genius_query", { text: "a" }, { _meta: { progressToken: 1 } }),
  call(23, "genius_query", { text: "a", visibility: "sensitive" }),
  call(24, "genius_query", { text: " " }),
  call(25, "genius_query", { text: "a", other: 1 }),
  call(26, "genius_query", { text: "a", k: 101 }),
  call(27, "genius_query"),
  call(28, "genius_query", { text: "unavailable" }),
  call(29, "genius_query", { text: "broken" }),
  call(30, "genius_query", { text: "private" }),
  call(31, "nope", {}),
  call(32, "nope"),
  call(40, "genius_card_feedback", { cardId: " card/1 ", rating: "good", source: "mcp", note: "n", queryId: "q" }),
  call(41, "genius_card_feedback", { cardId: "c", rating: "good", other: 1 }),
  call(42, "genius_card_feedback", { cardId: "c", rating: "bad" }),
  call(43, "genius_card_feedback", { cardId: "c", rating: "poor" }),
  call("四十四", "genius_card_feedback", { cardId: "c" }),
  { foo: 1 },
  [{ jsonrpc: "2.0", id: 50, method: "ping" }],
  { jsonrpc: "2.0", id: null, method: "ping" },
  { jsonrpc: "2.0", id: 1.5, method: "ping" },
  { jsonrpc: "1.0", id: 51, method: "ping" },
  { id: 52, method: "ping" },
  { jsonrpc: "2.0", id: 53 },
  { jsonrpc: "2.0", id: 54, result: {} },
  { jsonrpc: "2.0", method: "notifications/unknown" },
].map((message) => JSON.stringify(message));
lines.push("not json", "", "  ", "{\"jsonrpc\":\"2.0\",\"id\":60,\"method\":\"ping\"}\r");

const requests: { url: string; body: string }[] = [];
const fetchImplementation = (async (input: string | URL | Request, init?: RequestInit) => {
  const body = String(init?.body);
  requests.push({ url: String(input), body });
  const reply = replies.find((candidate) => body.includes(candidate.match))!;
  return new Response(reply.body, { status: reply.status });
}) as typeof fetch;

const stdin = new PassThrough();
const stdout = new PassThrough();
let output = "";
stdout.on("data", (chunk: Buffer) => { output += chunk.toString("utf8"); });
const client = new GeniusHttpClient({ baseUrl: "http://127.0.0.1:4230", fetch: fetchImplementation });
const server = createGeniusMcpServer(client, client);
await server.connect(new StdioServerTransport(stdin, stdout));
for (const line of lines) stdin.write(`${line}\n`);
stdin.write(`${JSON.stringify({ jsonrpc: "2.0", id: "last", method: "ping" })}\n`);

// 呼び出しの答えが全部出るまで待つ (出る数は上の表で決まっている)
const deadline = Date.now() + 10_000;
let size = -1;
while (Date.now() < deadline && !(output.includes("\"id\":\"last\"") && output.includes("\"id\":43") && output.length === size)) {
  size = output.length;
  await new Promise((resolve) => setTimeout(resolve, 100));
}
await server.close();
requests.sort((left, right) => (left.body < right.body ? -1 : 1));
writeFileSync(
  target,
  JSON.stringify({ replies, lines, responses: output.split("\n").filter(Boolean), requests }),
  "utf8",
);
