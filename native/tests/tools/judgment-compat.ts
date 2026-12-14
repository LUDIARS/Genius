// W4a の判断の規則 (DB を使わない部分) の Node 版と C++ 版の互換 (spec/plan/cpp-port.md の W4a)。
//   npx tsx native/tests/tools/judgment-compat.ts <出力先の .json>
// 癖のある入力を本物の TS の関数に渡して結果か失敗の文面を書き出す。C++ 版 (native/tests/outcome/judgment_compat_test.cpp) が
// 同じ入力で同じものを返すかを比べる。
import { writeFileSync } from "node:fs";

import { DistillationBackendError } from "../../../src/distill/distill-errors.js";
import type { CloneCard } from "../../../src/domain/card.js";
import { toElegantiaAntipattern } from "../../../src/elegantia/antipattern-payload.js";
import { qualityRouteEligible } from "../../../src/elegantia/quality-route-eligibility.js";
import { shouldArchive } from "../../../src/feedback/archive-policy.js";
import { classifyIngestError, redactPaths } from "../../../src/ingest/failure-classification.js";
import { formatOutcomeFollowupText } from "../../../src/outcome/followup-message.js";
import { followupDueWindow } from "../../../src/outcome/followup-window.js";
import { parseOutcomeReply } from "../../../src/outcome/outcome-reply.js";
import { summarizeOutcomeStats } from "../../../src/outcome/outcome-stats.js";
import { planSeatDecision } from "../../../src/seats/seat-decision.js";
import { toProposedSeat } from "../../../src/seats/seat-label.js";

const [target] = process.argv.slice(2);
if (target === undefined) throw new Error("usage: judgment-compat.ts <output.json>");

function attempt<T>(run: () => T): { result: T } | { error: string } {
  try {
    return { result: run() };
  } catch (error) {
    return { error: (error as Error).message };
  }
}

const long = "x".repeat(16_384);
const replies: Array<[string, string]> = [
  ["不一致\n予定より 1 週間遅れた", "card"],
  ["一致: 問題なく出せた\n採用: フラグ付きで出す", "x"],
  ["MATCH shipped fine", "x"],
  ["MiSmAtCh\tlate", "x"],
  ["matchless", "x"],
  ["match-ok", "x"],
  ["match", "x"],
  ["一致！結果", "x"],
  ["一致。\u3000結果", "x"],
  ["一致した", "x"],
  ["Ｍatch fullwidth", "x"],
  ["\n\n  不一致 :: 遅れた  \r\n\r\n 採用：別案 \n採用:\n補足", "card"],
  ["一致 ok", "   "],
  ["一致 ok\n採用 \u3000: 全角の空白", "x"],
  ["一致 ok\n採用案: 行の頭が採用でもコロンが無い", "x"],
  ["  \n\t\r\n", "x"],
  [`一致 ${long}`, "x"],
  [`一致 ${long.slice(1)}`, "x"],
  [`一致 ${"😀".repeat(8_192)}`, "x"],
  [`一致 ok`, `${"😀".repeat(8_192)}y`],
  ["一致\u2028改行\u2029", "x"],
  ["一致\u00a0nbsp", "x"],
  ["一致\ufeff", "x"],
  ["一致\r結果\r\n次", "x"],
];

const paths = [
  "cannot open source directory: C:\\Users\\someone\\Ars\\Review",
  "cannot open source directory: /home/someone/ars/review",
  "open D:/data/x.db failed",
  "at C:\\ end",
  "a/b and /x and ~/y/z and ./p/q and x/y/z",
  "see /usr/lib/ now",
  'path="/var/log/app.log" and \'C:/a b/c\' and <E:\\d|e>',
  "http://host/a/b and file:///srv/data/f.md",
  "C:/Users/someone and c:\\x\\y:z",
  "/home/a+b@c/d-e.f/g h",
  "日本語/ディレクトリ/ファイル と /日本/語",
  "\u3000/opt/x/y\u3000Z:/q\u00a0r",
  "pipe C:\\a|b\\c quote C:/a\"b/c apostrophe C:/a'b/c angle C:/a<b/c>d",
  "",
];

const managed = ["x".repeat(500), `${"😀".repeat(149)}xx`, `${"😀".repeat(150)}`, `${"a".repeat(299)}😀b`];

function card(overrides: Partial<CloneCard> = {}): CloneCard {
  return {
    id: "01CARD",
    domain: "work",
    visibility: "public",
    category: null,
    situation: "situation text",
    judgment: "judgment text",
    rationale: "rationale text",
    tags: ["t1", "t2"],
    confidence: 0.9,
    sourceRef: "memory:private/notes.md#card-sha256-abc",
    sourceTier: 1,
    decidedBy: null,
    supersededBy: null,
    retiredAt: null,
    discardedAt: null,
    discardReason: null,
    createdAt: 1,
    updatedAt: 1,
    ...overrides,
  };
}

const judgments = [
  "Ship behind a feature flag",
  "  a\n\tb\u3000c  \r\n d ",
  "x".repeat(600),
  "x".repeat(601),
  `${"x".repeat(598)}😀z`,
  `${"x".repeat(597)}😀z`,
  "😀".repeat(400),
  "\u3000\u3000",
  "first line\r\nsecond",
  "  padded first line  \nsecond",
  "\nstarts with a newline",
  `${"y".repeat(119)}😀`,
  `${"y".repeat(119)}😀z`,
  `${"y".repeat(120)}`,
  `${"y".repeat(121)}`,
];

const output = {
  replies: replies.map(([text, judgment]) => ({ text, judgment, ...parseOutcomeReply(text, judgment) })),
  paths: paths.map((text) => ({ text, redacted: redactPaths(text) })),
  managed: managed.map((text) => ({ text, message: classifyIngestError(new DistillationBackendError(text)).message })),
  followups: judgments.flatMap((judgment) =>
    (["public", "sensitive"] as const).map((visibility) => ({
      judgment,
      visibility,
      text: formatOutcomeFollowupText(card({ judgment, visibility }), 14),
    }))),
  antipatterns: judgments.map((judgment) => ({ judgment, payload: toElegantiaAntipattern(card({ judgment })) })),
  eligibility: [
    {},
    { visibility: "sensitive" as const },
    { supersededBy: "01NEXT" },
    { retiredAt: 0 },
    { discardedAt: 5 },
  ].map((overrides) => ({ overrides, eligible: qualityRouteEligible(card(overrides)) })),
  windows: [
    [100 * 86_400_000, 14, 7],
    [0, 1, 1],
    [1, 14, 7],
    [Number.MAX_SAFE_INTEGER, 1, 1],
    [-1, 14, 7],
    [100, 0, 7],
    [100, 14, 0],
  ].map(([now, delay, window]) => ({ now, delay, window, ...attempt(() => followupDueWindow(now!, delay!, window!)) })),
  archive: [
    [{ great: 0, good: 0, poor: 0, notInCase: 50 }, null],
    [{ great: 0, good: 0, poor: 2, notInCase: 0 }, null],
    [{ great: 5, good: 5, poor: 3, notInCase: 0 }, null],
    [{ great: 0, good: 1, poor: 3, notInCase: 0 }, null],
    [{ great: 1, good: 1, poor: 3, notInCase: 9 }, null],
    [{ great: 2, good: 0, poor: 3, notInCase: 0 }, null],
    [{ great: 0, good: 0, poor: 3, notInCase: 0 }, { minimumPoor: 3, poorRatio: 1 }],
    [{ great: 0, good: 0, poor: 1, notInCase: 0 }, { minimumPoor: 0, poorRatio: 0.5 }],
    [{ great: 0, good: 0, poor: 1, notInCase: 0 }, { minimumPoor: 1, poorRatio: 0 }],
    [{ great: 0, good: 0, poor: 1, notInCase: 0 }, { minimumPoor: 1, poorRatio: 1.5 }],
  ].map(([summary, thresholds]) => ({
    summary,
    thresholds,
    ...attempt(() => (thresholds === null ? shouldArchive(summary as never) : shouldArchive(summary as never, thresholds as never))),
  })),
  stats: [
    { seat: null, from: null, to: null },
    { seat: "devops", from: 1, to: 2 },
    { seat: "ad", from: null, to: null },
    { seat: "quality", from: null, to: 9 },
  ].map((query) => ({
    query,
    ...attempt(() => summarizeOutcomeStats([
      { seat: "devops", verdict: "match", count: 3 },
      { seat: "devops", verdict: "mismatch", count: 1 },
      { seat: null, verdict: "mismatch", count: 2 },
      { seat: "quality", verdict: "match", count: 1 },
      { seat: "pm", verdict: "mismatch", count: 2 },
      { seat: "devops", verdict: "match", count: 2 },
    ], query as never)),
  })),
  seats: ["none", "po", "devops", "ceo", "None", ""].map((label) => ({ label, ...attempt(() => toProposedSeat(label)) })),
  decisions: [
    [{ status: "proposed", proposedSeat: "devops" }, { action: "confirm" }],
    [{ status: "proposed", proposedSeat: "devops" }, { action: "confirm", seat: "pm" }],
    [{ status: "proposed", proposedSeat: "devops" }, { action: "confirm", seat: null }],
    [{ status: "proposed", proposedSeat: null }, { action: "confirm" }],
    [{ status: "proposed", proposedSeat: "devops" }, { action: "reject" }],
    [{ status: "confirmed", proposedSeat: "devops" }, { action: "reject" }],
    [{ status: "rejected", proposedSeat: "devops" }, { action: "confirm" }],
  ].map(([proposal, decision]) => ({
    proposal,
    decision,
    plan: planSeatDecision(
      { cardId: "c1", confidence: 1, decidedSeat: null, decidedBy: null, decidedAt: null, createdAt: 1, ...proposal } as never,
      { decidedBy: "neco", ...decision } as never,
    ),
  })),
};
writeFileSync(target, `${JSON.stringify(output, null, 2)}\n`);
