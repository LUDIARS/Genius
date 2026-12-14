// リーダの Node 版と C++ 版の互換 (spec/plan/cpp-port.md の W2)。
//   npx tsx native/tests/tools/reader-compat.ts <作るディレクトリ> <出力先の .json>
// 癖のあるファイル (BOM・CRLF・改行文字・不正な UTF-8・見出しの後戻り・frontmatter の数値と key の順・
// 名前の UTF-16 順・シンボリックリンク・同じ mtime) をディレクトリに作り、Node 版のリーダで読んだ結果を書き出す。
// C++ 版 (native/tests/readers/node_compat_test.cpp) が同じディレクトリを読み、mtimeMs まで同じかを比べる。
// 合成データだけを書く (実データは使わない)。
import { mkdirSync, rmSync, symlinkSync, utimesSync, writeFileSync } from "node:fs";
import { join } from "node:path";

import { serializeReaderCursor } from "../../../src/readers/cursor.js";
import { ChannelArchiveReader } from "../../../src/readers/channel-archive-reader.js";
import { ClaudeJsonlReader } from "../../../src/readers/claude-jsonl-reader.js";
import { CodexJsonlReader } from "../../../src/readers/codex-jsonl-reader.js";
import { MemoriaReader, type FetchImplementation } from "../../../src/readers/memoria-reader.js";
import { MemoryReader } from "../../../src/readers/memory-reader.js";
import { ReviewReader } from "../../../src/readers/review-reader.js";
import { SessionLogReader } from "../../../src/readers/session-log-reader.js";
import type {
  ListDocumentsOptions,
  ReaderCursor,
  SourceDocumentContent,
  SourceDocumentDescriptor,
  SourceReader,
} from "../../../src/readers/source-reader.js";

const [root, output] = process.argv.slice(2);
if (root === undefined || output === undefined) {
  throw new Error("usage: reader-compat.ts <directory> <output.json>");
}

// ファイルごとに小数の秒を含む mtime を付ける (同じ値の組も作り、locator での並びを見る)
let clock = 1_700_000_000.123456;
function write(path: string, content: string | Buffer, mtime?: number): void {
  mkdirSync(join(path, ".."), { recursive: true });
  writeFileSync(path, content);
  clock += 1.000731;
  const seconds = mtime ?? clock;
  utimesSync(path, seconds, seconds);
}

const MARKDOWN: Record<string, string | Buffer> = {
  "a-basic.md": "---\ntitle: \"Prefer explicit failure\"\ntags:\n  - reliability\n  - ingestion\nconfidence: 0.9\nmetadata:\n  type: feedback\n---\n# Failure handling\n\nBody.\n",
  "b-crlf.md": "﻿---\r\ntitle: 'Quoted'\r\n---\r\n# Head\r\nbody\r\n",
  "c-headings.md": "#  \n# \n## spaced ##  \n####### seven\n#\tTab heading #\n# a\rb\n# x y\n#    \n```\n# not heading\n```\n~~~js\n# also not\n~~~\n### trailing ### more\n#### closing ###   \n",
  "d-numbers.md": "---\nhex: 0x1F\noct: 0o17\nbin: 0b101\nexp: 1e21\nsmall: 1e-7\nneg: -0\ninf: Infinity\nnan: NaN\nsingle: \"\nlist: [1, two, 'three', , 4.50]\n10: a\n2: b\nb: c\na: d\nsp: \"  padded  \"\ntilde: ~\nbool: true\nfull: 　１２　\n---\n# Numbers\n",
  "e-lists.md": "---\ntags:\n  - one\n  -   \n  - 　x\n# comment\n  - after-comment\n\n  - after-blank\nother: 1\nempty:\nlast: 2\n---\nbody\n",
  "f-malformed.md": "---\ntitle: x\n# no closing fence\n",
  "g-deep.md": "---\nmetadata:\n  a: 1\n    c: 2\n---\nbody\n",
  "h-empty-body.md": "---\ntitle: t\n---\n   \n",
  "i-whitespace.md": "　\n \n",
  "j-invalid-utf8.md": Buffer.concat([
    Buffer.from("# Bad "),
    Buffer.from([0xff, 0xfe]),
    Buffer.from(" name\n"),
    Buffer.from([0xe3, 0x81]),
    Buffer.from(" truncated\n"),
    Buffer.from([0xed, 0xa0, 0x80]),
    Buffer.from(" surrogate\n"),
    Buffer.from([0xf0, 0x9f, 0x98]),
  ]),
  "UPPER.MD": "# Upper extension\n",
  "k-.md": "# private use\n",
  "k-😀.md": "# astral\n",
  "l-proto.md": "---\n__proto__: x\n---\nbody\n",
  "m-dup.md": "---\na: 1\na: 2\n---\nbody\n",
  "n-nested-list.md": "---\nmetadata:\n  - a\n---\nbody\n",
  "o-nested-blank.md": "---\nmetadata:\n  type: feedback\n\n  other: 2\nafter: 3\n---\nbody\n",
  "p-weird-value.md": "---\nweird: a b\n---\nbody\n",
  "q-lead-terminator.md": "---\nlead: value\ntitle:   　\n---\n#  Spaced title  \n",
  "r-title-number.md": "---\ntitle: 42\n---\n\n# From heading\n",
  "skip.txt": "# not markdown\n",
  "nested/inner.md": "# Inner\n\ntext\n",
  "nested/deeper/x.md": "plain text without heading\n",
};

function makeMarkdownTree(directory: string): void {
  for (const [name, content] of Object.entries(MARKDOWN)) write(join(directory, name), content);
  // 同じ mtime の 2 ファイル (locator で並ぶ)
  write(join(directory, "tie-b.md"), "# tie b\n", 1_700_000_500.5);
  write(join(directory, "tie-a.md"), "# tie a\n", 1_700_000_500.5);
  // 同じ mtime で、UTF-16 の順 (😀 が先) と UTF-8 のバイト順 (U+E000 が先) が逆になる組
  write(join(directory, "tie-\ue000.md"), "# tie private use\n", 1_700_000_600.25);
  write(join(directory, "tie-😀.md"), "# tie astral\n", 1_700_000_600.25);
  // シンボリックリンクは Node の Dirent では file でも directory でもないので飛ばされる
  symlinkSync(join(directory, "a-basic.md"), join(directory, "link.md"));
  symlinkSync(join(directory, "nested"), join(directory, "linked-dir"));
}

function makeReviewTree(directory: string): void {
  write(join(directory, "latest.json"), JSON.stringify({ date: "2026-05-01" }));
  write(join(directory, "2026-05-01", "ROOT.md"), "# Root level review\n");
  write(
    join(directory, "proj-a", "latest.json"),
    "{\"date\":\"2026-07-01\",\"10\":1,\"2\":2,\"repo\":\"LUDIARS/a\",\"n\":1e21,\"m\":0.1,\"neg\":-0,\"u\":\"\\u2028 \\u0007 \\ud83d\\ude00\",\"nested\":{\"b\":[],\"a\":{}},\"repo\":\"LUDIARS/a2\"}",
  );
  write(join(directory, "proj-a", "2026-07-01", "REVIEW.md"), "no heading here\n");
  write(join(directory, "proj-a", "2026-07-01", "sub", "Extra.MD"), "# Extra\n");
  write(join(directory, "proj-a", "2026-06-01", "OLD.md"), "# old\n");
  write(join(directory, "proj-b", "LATEST.JSON"), JSON.stringify({ date: "2026-07-02", repo: 7 }));
  write(join(directory, "proj-b", "2026-07-02", "r.md"), "   \n");
  write(join(directory, "proj-c", "latest.json"), JSON.stringify({ date: "2026-01-01" }));
  write(join(directory, "proj-d", "latest.json"), JSON.stringify({ date: "2026-08-01" }));
  write(join(directory, "proj-d", "2026-08-01", "review.json"), "{}");
  write(join(directory, "deep", "x", "latest.json"), "not read: depth 3");
}

const line = (value: unknown): string => `${JSON.stringify(value)}\n`;
const lictor = (id: string): unknown => ({
  type: "attachment",
  attachment: { type: "environment", snapshot: { additionalWorkingDirectories: [`/home/u/.lictor/LICTOR/Sessions/${id}//`, 7] } },
});

function makeClaudeTree(directory: string): void {
  write(join(directory, "a-mixed.jsonl"), [
    line({ type: "system", message: { role: "system", content: "  Follow the rules.\u3000" } }),
    line({ type: "user", message: "plain string message" }),
    line({ type: "human", message: { role: null, content: [{ type: "text", text: "role falls back to type" }] } }),
    line({ role: "agent", content: [{ type: "tool_use", text: "hidden" }, { type: "tool_result", content: "hidden" }, "  bare  ", { content: [{ text: "nested" }] }, { content: 7 }] }),
    line({ type: "assistant", message: { role: "assistant", content: null }, content: "record content" }),
    line({ type: "assistant", message: { role: "assistant", content: "   " } }),
    line({ type: "progress", data: { text: "not a turn" } }),
    line({ role: "assistant", role2: "x", content: 42 }),
    "{\"role\":\"assistant\",\"role\":\"user\",\"content\":\"duplicate key: last wins\"}\n",
  ].join(""));
  write(join(directory, "b-bom-cr.jsonl"), `\ufeff${JSON.stringify({ role: "user", content: "one" })}\r${JSON.stringify({ role: "assistant", content: "two" })}\r\n\r\n   \n${JSON.stringify({ role: "system", content: "three" })}`);
  write(join(directory, "c-malformed.jsonl"), `${line({ role: "user", content: "ok" })}\n{"role":`);
  write(join(directory, "d-nonobject.jsonl"), `${line({ role: "user", content: "ok" })}[1, 2]\n`);
  write(join(directory, "e-empty.jsonl"), line({ type: "session_meta" }) + line({ role: "tool", content: "x" }));
  write(join(directory, "f-env.jsonl"), line(lictor("lictor-0123abcd-0000-4000-8000-00000000beef")) + line({ role: "user", content: "mentions lictor-ffffffff-0000-4000-8000-000000000000" }));
  write(join(directory, "g-env-two.jsonl"), line(lictor("lictor-00000000-0000-4000-8000-000000000001")) + line(lictor("lictor-00000000-0000-4000-8000-000000000002")) + line({ role: "user", content: "x" }));
  write(join(directory, "h-env-late.jsonl"), line({ role: "user", content: "x" }).repeat(500) + line(lictor("lictor-00000000-0000-4000-8000-000000000003")));
  write(join(directory, "i-env-broken.jsonl"), "{\"environment\": broken\n" + line({ role: "user", content: "x" }));
  write(join(directory, "j-env-nolist.jsonl"), line({ attachment: { type: "environment", snapshot: { additionalWorkingDirectories: "nope" } } }) + line({ role: "user", content: "x" }));
  write(join(directory, "k-invalid-utf8.jsonl"), Buffer.concat([Buffer.from("{\"role\":\"user\",\"content\":\"bad "), Buffer.from([0xc3, 0x28, 0xe2, 0x82]), Buffer.from(" end\"}\n")]));
  write(join(directory, "UPPER.JSONL"), line({ role: "user", content: "upper" }));
  write(join(directory, ".jsonl"), line({ role: "user", content: "only extension" }));
  write(join(directory, "sub", ".jsonl"), line({ role: "user", content: "only extension in sub" }));
  write(join(directory, "sub", "x.jsonl.jsonl"), line({ role: "user", content: "double extension" }));
  write(join(directory, "tie-b.jsonl"), line({ role: "user", content: "tie b" }), 1_700_009_000.75);
  write(join(directory, "tie-a.jsonl"), line({ role: "user", content: "tie a" }), 1_700_009_000.75);
  write(join(directory, "notes.txt"), "not jsonl");
}

function makeCodexTree(directory: string): void {
  write(join(directory, "2026", "s.jsonl"), [
    line({ type: "session_meta", payload: { id: "synthetic" } }),
    line({ type: "response_item", payload: { type: "message", role: "user", content: [{ type: "input_text", text: "Choose." }] } }),
    line({ type: "response_item", payload: { type: "message", role: "developer", content: "skipped role" } }),
    line({ type: "response_item", payload: { type: "reasoning", content: "skipped type" } }),
    line({ type: "event_msg", payload: { type: "user_message", message: "event user" } }),
    line({ type: "event_msg", payload: { type: "agent_message", message: [{ text: "event agent" }] } }),
    line({ type: "event_msg", payload: { type: "token_count" } }),
    line({ type: "event_msg", payload: "not a record", role: "system", content: "falls through" }),
    line({ role: "human", content: "top-level role" }),
  ].join(""));
}

function makeBrokenReviewTree(directory: string, manifest: string): void {
  write(join(directory, "p", "latest.json"), manifest);
}

function descriptorJson(descriptor: SourceDocumentDescriptor): Record<string, unknown> {
  return {
    source: descriptor.source,
    tier: descriptor.tier,
    locator: descriptor.locator,
    mtimeMs: descriptor.mtimeMs,
    sizeBytes: descriptor.sizeBytes ?? null,
    nativeId: descriptor.nativeId ?? null,
  };
}

function cursorJson(cursor: ReaderCursor | null): string | null {
  return cursor === null ? null : serializeReaderCursor(cursor);
}

async function collect(content: SourceDocumentContent): Promise<Record<string, unknown>> {
  if (typeof content === "string") return { content };
  let text = "";
  try {
    for await (const chunk of content) text += chunk;
    return { content: text };
  } catch (error) {
    return { content: text, contentError: (error as Error).message };
  }
}

// budget を付けて空になるまで読み進めた各回の locator と cursor (Tier 2 の追いつき・backfill の並び)
async function sequence(reader: SourceReader, options: ListDocumentsOptions): Promise<unknown[]> {
  const steps = [];
  let cursor: ReaderCursor | null = null;
  for (let i = 0; i < 30; i += 1) {
    const batch = await reader.listDocuments(cursor, options);
    steps.push({ locators: batch.documents.map((item) => item.locator), cursor: cursorJson(batch.nextCursor) });
    if (batch.documents.length === 0) break;
    cursor = batch.nextCursor;
  }
  return steps;
}

async function dump(name: string, reader: SourceReader): Promise<Record<string, unknown>> {
  try {
    const batch = await reader.listDocuments(null);
    const again = await reader.listDocuments(batch.nextCursor);
    const documents = [];
    for (const descriptor of batch.documents) {
      try {
        const document = await reader.readDocument(descriptor);
        documents.push({
          locator: descriptor.locator,
          sourceRef: document.sourceRef,
          title: document.title,
          ...await collect(document.content),
          metadata: document.metadata,
        });
      } catch (error) {
        documents.push({ locator: descriptor.locator, error: (error as Error).message });
      }
    }
    return {
      name,
      list: batch.documents.map(descriptorJson),
      nextCursor: cursorJson(batch.nextCursor),
      again: again.documents.map(descriptorJson),
      againCursor: cursorJson(again.nextCursor),
      documents,
      ...(reader.tier === 2
        ? { budget1: await sequence(reader, { budgetFiles: 1 }), budget3: await sequence(reader, { budgetFiles: 3 }) }
        : {}),
    };
  } catch (error) {
    return { name, error: (error as Error).message };
  }
}

// --- Memoria: 応答を決めた偽の fetch で読む。シナリオは <root>/memoria-scenarios.json に書き、C++ 版も同じ応答で読む ---
// body は 16 進のバイト列 (不正な UTF-8 も渡せるように)。載っていない endpoint は 404
interface MemoriaScenario {
  name: string;
  startMonth: string;
  nowMs: number;
  responses: Record<string, { status: number; body: string }>;
}

function hex(text: string | Buffer): string {
  return (typeof text === "string" ? Buffer.from(text, "utf8") : text).toString("hex");
}

function ok(value: unknown): { status: number; body: string } {
  return { status: 200, body: hex(JSON.stringify(value)) };
}

const JULY_17_2026 = Date.UTC(2026, 6, 17, 12);
const LOCAL_TABULA = { "/api/tabula": ok({ url: "https://tabula.invalid/", mode: "local" }) };
const EMPTY_LISTS = {
  ...LOCAL_TABULA,
  "/api/tabula/pages?offset=0": ok({ items: [], nextOffset: null }),
  "/api/tasks?limit=200&offset=0&kind=all": ok({ items: [] }),
};

function memoriaScenarios(): MemoriaScenario[] {
  const firstTaskPage = Array.from({ length: 200 }, (_, index) => ({
    id: index,
    title: `Task ${index}`,
    updated_at: 1_783_000_000_000 + (index % 7) * 1000.25,
  }));
  return [
    {
      name: "memoria",
      startMonth: "2026-05",
      nowMs: JULY_17_2026,
      responses: {
        "/api/diary?month=2026-05": ok({
          month: "2026-05",
          items: [
            { date: "2026-05-03" },
            { date: "2026-05-04", updated_at: "2026-05-04 10:00:00" },
            { date: "2026-05-05", created_at: 1_746_000_000_000.5, updated_at: null },
            { date: "2026-05-06", updated_at: "2026-03-08T02:30:00" },
            { date: "2026-05-07", updated_at: "2026-11-01T01:30:00" },
            { date: "2026-05-08", updated_at: "2026-05-08T09:00:00+09:00" },
          ],
        }),
        "/api/diary?month=2026-06": ok({ month: "2026-06", items: [] }),
        "/api/diary?month=2026-07": ok({
          month: "2026-07",
          items: [
            { date: "2026-07-01", updated_at: "2026-07-01T00:00:00.000Z" },
            { date: "2026-07-02", updated_at: "2026-07-01T00:00:00.000Z" },
            { date: "2026-07-03", updated_at: 0 },
          ],
        }),
        "/api/diary/2026-05-03": ok({ date: "2026-05-03", summary: "  diary summary  ", body: "x" }),
        "/api/diary/2026-05-04": { status: 500, body: hex("boom") },
        "/api/diary/2026-05-05": { status: 200, body: hex("{\"date\":") },
        "/api/diary/2026-05-06": ok([1, 2]),
        "/api/diary/2026-05-07": { status: 200, body: hex("\uFEFF{\"title\":\"bom\",\"2\":1,\"1\":0}") },
        "/api/diary/2026-05-08": {
          status: 200,
          body: hex(Buffer.concat([Buffer.from("{\"title\":\"bad "), Buffer.from([0xff, 0xe3, 0x81]), Buffer.from("\"}")])),
        },
        "/api/diary/2026-07-01": ok({ title: "   ", summary: "", date: "2026-07-01", n: 1e21, f: 0.1 }),
        "/api/diary/2026-07-02": ok({ title: 5 }),
        "/api/diary/2026-07-03": ok({ text: "日本語\u0001\u2028" }),
        ...LOCAL_TABULA,
        "/api/tabula/pages?offset=0": ok({
          items: [
            { id: "page_1", title: "Page", ownerName: "me", updatedAt: "2026-07-04T00:00:00.000Z" },
            { id: " spaced-2 ", updatedAt: "2026-07-05" },
          ],
          nextOffset: 2,
        }),
        "/api/tabula/pages?offset=2": ok({
          items: [{ id: 30, updatedAt: 1_783_200_000_000.5 }],
          nextOffset: null,
        }),
        "/api/tabula/pages/page_1": ok({ document: { title: "  Page title  ", html: "<p>本文\u2028</p>" } }),
        "/api/tabula/pages/spaced-2": ok({ document: { html: "<p>no title</p>" } }),
        "/api/tabula/pages/30": { status: 403, body: hex("{\"error\":\"local_only\"}") },
        "/api/tasks?limit=200&offset=0&kind=all": ok({ items: firstTaskPage }),
        "/api/tasks?limit=200&offset=200&kind=all": ok({
          items: [
            { id: 700, title: "Task", details: "read-only", updated_at: "2026-07-03T01:00:00.000Z", done: false },
            { id: "x y", summary: "  summary task  ", created_at: 1_783_100_000_000 },
            { id: " spaced id ", updated_at: "2026-07-04" },
            { id: "a/b?c#d ü😀", created_at: "2026-07-05T10:00:00Z" },
            { id: 1e21, updated_at: "+002026-07-06T00:00:00.000Z" },
            { id: 1.5, updated_at: "2026-07-06T00:00:00.000-05:00" },
          ],
          total: 206,
        }),
      },
    },
    { name: "memoria-http-error", startMonth: "2026-07", nowMs: JULY_17_2026, responses: { "/api/diary?month=2026-07": { status: 503, body: hex("down") } } },
    { name: "memoria-month-mismatch", startMonth: "2026-07", nowMs: JULY_17_2026, responses: { "/api/diary?month=2026-07": ok({ month: "2026-06", items: [] }) } },
    { name: "memoria-items-missing", startMonth: "2026-07", nowMs: JULY_17_2026, responses: { "/api/diary?month=2026-07": ok({ month: "2026-07" }) } },
    { name: "memoria-bad-date", startMonth: "2026-07", nowMs: JULY_17_2026, responses: { "/api/diary?month=2026-07": ok({ month: "2026-07", items: [{ date: "2026-7-1" }] }) } },
    { name: "memoria-other-month", startMonth: "2026-07", nowMs: JULY_17_2026, responses: { "/api/diary?month=2026-07": ok({ month: "2026-07", items: [{ date: "2026-06-30" }] }) } },
    { name: "memoria-item-not-object", startMonth: "2026-07", nowMs: JULY_17_2026, responses: { "/api/diary?month=2026-07": ok({ month: "2026-07", items: ["x"] }) } },
    {
      name: "memoria-duplicate",
      startMonth: "2026-07",
      nowMs: JULY_17_2026,
      responses: { ...EMPTY_LISTS, "/api/diary?month=2026-07": ok({ month: "2026-07", items: [{ date: "2026-07-01" }, { date: "2026-07-01" }] }) },
    },
    {
      name: "memoria-no-timestamp",
      startMonth: "2026-07",
      nowMs: JULY_17_2026,
      responses: { "/api/diary?month=2026-07": ok({ month: "2026-07", items: [{ date: "2026-07-01", updated_at: "1969-12-31T23:59:59Z" }] }) },
    },
    {
      name: "memoria-bad-id",
      startMonth: "2026-07",
      nowMs: JULY_17_2026,
      responses: {
        ...LOCAL_TABULA,
        "/api/diary?month=2026-07": ok({ month: "2026-07", items: [] }),
        "/api/tabula/pages?offset=0": ok({ items: [{ id: true, updatedAt: 1 }], nextOffset: null }),
      },
    },
    {
      name: "memoria-tasks-not-array",
      startMonth: "2026-07",
      nowMs: JULY_17_2026,
      responses: {
        ...EMPTY_LISTS,
        "/api/diary?month=2026-07": ok({ month: "2026-07", items: [] }),
        "/api/tasks?limit=200&offset=0&kind=all": ok({ items: {} }),
      },
    },
    {
      name: "memoria-repeated-id",
      startMonth: "2026-07",
      nowMs: JULY_17_2026,
      responses: {
        ...LOCAL_TABULA,
        "/api/diary?month=2026-07": ok({ month: "2026-07", items: [] }),
        "/api/tabula/pages?offset=0": ok({ items: [{ id: "a", updatedAt: 1 }, { id: " a ", updatedAt: 2 }], nextOffset: null }),
      },
    },
    {
      name: "memoria-tabula-shared",
      startMonth: "2026-07",
      nowMs: JULY_17_2026,
      responses: {
        "/api/diary?month=2026-07": ok({ month: "2026-07", items: [] }),
        "/api/tabula": ok({ url: "https://tabula.invalid/", mode: "shared" }),
        "/api/tasks?limit=200&offset=0&kind=all": ok({ items: [] }),
      },
    },
    {
      name: "memoria-tabula-no-mode",
      startMonth: "2026-07",
      nowMs: JULY_17_2026,
      responses: { "/api/diary?month=2026-07": ok({ month: "2026-07", items: [] }), "/api/tabula": ok({ mode: 1 }) },
    },
    {
      name: "memoria-tabula-bad-id",
      startMonth: "2026-07",
      nowMs: JULY_17_2026,
      responses: {
        ...LOCAL_TABULA,
        "/api/diary?month=2026-07": ok({ month: "2026-07", items: [] }),
        "/api/tabula/pages?offset=0": ok({ items: [{ id: "a b", updatedAt: 1 }], nextOffset: null }),
      },
    },
    {
      name: "memoria-tabula-bad-next-offset",
      startMonth: "2026-07",
      nowMs: JULY_17_2026,
      responses: {
        ...LOCAL_TABULA,
        "/api/diary?month=2026-07": ok({ month: "2026-07", items: [] }),
        "/api/tabula/pages?offset=0": ok({ items: [], nextOffset: 1.5 }),
      },
    },
    {
      name: "memoria-tabula-no-timestamp",
      startMonth: "2026-07",
      nowMs: JULY_17_2026,
      responses: {
        ...LOCAL_TABULA,
        "/api/diary?month=2026-07": ok({ month: "2026-07", items: [] }),
        "/api/tabula/pages?offset=0": ok({ items: [{ id: "a", updatedAt: null, updated_at: 1 }], nextOffset: null }),
      },
    },
    { name: "memoria-malformed-list", startMonth: "2026-07", nowMs: JULY_17_2026, responses: { "/api/diary?month=2026-07": { status: 200, body: hex("") } } },
    { name: "memoria-future-start", startMonth: "2026-08", nowMs: JULY_17_2026, responses: {} },
    // ニューヨークでは 2026-08-01T02:00Z はまだ 7 月 31 日
    { name: "memoria-local-month", startMonth: "2026-08", nowMs: Date.UTC(2026, 7, 1, 2), responses: {} },
  ];
}

function memoriaFetch(scenario: MemoriaScenario): FetchImplementation {
  return async (input) => {
    const url = new URL(String(input));
    const response = scenario.responses[`${url.pathname}${url.search}`];
    if (response === undefined) return new Response("{}", { status: 404 });
    return new Response(Buffer.from(response.body, "hex"), { status: response.status });
  };
}

rmSync(root, { recursive: true, force: true });
for (const name of ["memory", "session-logs", "channel-archives"]) makeMarkdownTree(join(root, name));
makeReviewTree(join(root, "review"));
makeClaudeTree(join(root, "claude"));
makeCodexTree(join(root, "codex"));
makeBrokenReviewTree(join(root, "review-malformed"), "not-json");
makeBrokenReviewTree(join(root, "review-bad-date"), JSON.stringify({ date: "2026-7-1" }));
makeBrokenReviewTree(join(root, "review-bom"), "﻿{\"date\":\"2026-07-01\"}");

const results = [
  await dump("memory", new MemoryReader(join(root, "memory"))),
  await dump("session-logs", new SessionLogReader(join(root, "session-logs"))),
  await dump("channel-archives", new ChannelArchiveReader(join(root, "channel-archives"))),
  await dump("review", new ReviewReader(join(root, "review"))),
  await dump("review-malformed", new ReviewReader(join(root, "review-malformed"))),
  await dump("review-bad-date", new ReviewReader(join(root, "review-bad-date"))),
  await dump("review-bom", new ReviewReader(join(root, "review-bom"))),
  await dump("claude", new ClaudeJsonlReader(join(root, "claude"))),
  await dump("codex", new CodexJsonlReader(join(root, "codex"))),
  await dump("missing", new MemoryReader(join(root, "does-not-exist"))),
];
const scenarios = memoriaScenarios();
writeFileSync(join(root, "memoria-scenarios.json"), JSON.stringify(scenarios));
for (const scenario of scenarios) {
  const warnings: string[] = [];
  const result = await dump(scenario.name, new MemoriaReader("http://127.0.0.1:5180", memoriaFetch(scenario), {
    diaryHistoryStartMonth: scenario.startMonth,
    now: () => new Date(scenario.nowMs),
    warningSink: (message) => warnings.push(message),
  }));
  results.push({ ...result, warnings });
}
writeFileSync(output, JSON.stringify(results, null, 2));
