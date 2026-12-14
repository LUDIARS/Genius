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
writeFileSync(output, JSON.stringify(results, null, 2));
