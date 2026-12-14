// DistillationService (と LlmPublicCardGate) の Node 版と C++ 版の互換 (spec/plan/cpp-port.md の W3b)。
//   npx tsx native/tests/tools/distillation-compat.ts <出力先の .json>
// 用途ごとに出力を決めた偽の LLM と偽の保存先で本物の DistillationService を動かし、LLM への依頼
// (system prompt と本文)・保存したカード・置き換え・警告・結果か失敗の文面を書き出す。
// C++ 版 (native/tests/distill/distillation_compat_test.cpp) が同じ入力で同じものを出すかを比べる。
// カードの出力の検証 (zod) の issue は、失敗の文面と頼み直しの指示を通して比べる。
import { writeFileSync } from "node:fs";

import type { CloneCard, CreateCardInput, DistilledCard } from "../../../src/domain/card.js";
import type { DistillCompletionRequest, DistillLlm } from "../../../src/distill/distill-llm.js";
import { DistillationService, type DistillationCardGateway } from "../../../src/distill/distillation-service.js";
import { LlmPublicCardGate } from "../../../src/distill/public-card-gate.js";
import type { SourceDocument } from "../../../src/readers/source-reader.js";

const [target] = process.argv.slice(2);
if (target === undefined) throw new Error("usage: distillation-compat.ts <output.json>");

interface Scenario {
  name: string;
  mode: "distill" | "discarded";
  // 用途ごとの出力。使い切ったら最後のものを返し続ける。空なら LLM が失敗する
  cards: string[];
  sensitive: string[];
  merge: string[];
  duplicate: DistilledCard | null;
}

const base: DistilledCard = {
  domain: "work",
  visibility: "sensitive",
  category: "impl-design",
  situation: "When two implementation paths are viable",
  judgment: "Choose the path with explicit failure modes",
  rationale: "It keeps defects observable",
  tags: ["design"],
  confidence: 0.9,
};
const card = (overrides: Record<string, unknown> = {}) => ({ ...base, ...overrides });
const without = (key: string) => Object.fromEntries(Object.entries(base).filter(([name]) => name !== key));
const batch = (...cards: unknown[]) => JSON.stringify({ cards });

const outputs: Record<string, unknown> = {
  "valid": { cards: [card()] },
  "padded text and tags": { cards: [card({ situation: "  s  ", tags: [" a ", "b"] })] },
  "unknown keys": { cards: [card({ leak: "x" })], other: 1 },
  "tags omitted": { cards: [without("tags")] },
  "empty batch": { cards: [] },
  "confidence bounds": { cards: [card({ confidence: 0 }), card({ confidence: 1, judgment: "j2" })] },
  "confidence over": { cards: [card({ confidence: 1.5 })] },
  "confidence under": { cards: [card({ confidence: -0.1 })] },
  "confidence string": { cards: [card({ confidence: "0.9" })] },
  "confidence missing": { cards: [without("confidence")] },
  "category null": { cards: [card({ category: null })] },
  "category missing": { cards: [without("category")] },
  "category padded": { cards: [card({ category: " review " })] },
  "category off": { cards: [card({ category: "quality" }), card({ category: "security" })] },
  "domain and visibility": { cards: [card({ domain: "life", visibility: "private" })] },
  "blank text": { cards: [card({ situation: " \n\t ", judgment: "", rationale: 3 })] },
  "long text": { cards: [card({ rationale: "x".repeat(16_385) })] },
  "long text by utf16": { cards: [card({ rationale: "😀".repeat(8_193) })] },
  "max text": { cards: [card({ rationale: "😀".repeat(8_192) })] },
  "tag issues": { cards: [card({ tags: ["a", 1, " ", "x".repeat(129)] })] },
  "too many tags": { cards: [card({ tags: Array.from({ length: 33 }, (_, i) => `t${i}`) })] },
  "too many bad tags": { cards: [card({ tags: Array.from({ length: 33 }, () => 1) })] },
  "tags null": { cards: [card({ tags: null })] },
  "tags object": { cards: [card({ tags: { a: 1 } })] },
  "card not object": { cards: ["x", null, [], card()] },
  "cards not array": { cards: { 0: card() } },
  "cards missing": { card: card() },
  "root array": [card()],
  "root null": null,
  "everything wrong": { cards: [{ extra: 1, confidence: 2, tags: Array(40).fill(""), situation: "  ", domain: "x" }] },
  "many cards wrong": { cards: [card({ category: "a" }), card({ category: "b" }), card({ domain: 1 }), card({ tags: 3 }), card({ confidence: null }), card({ judgment: null })] },
  "huge confidence": "RAW:{\"cards\":[{\"domain\":\"work\",\"visibility\":\"sensitive\",\"category\":\"review\",\"situation\":\"s\",\"judgment\":\"j\",\"rationale\":\"r\",\"confidence\":1e400}]}",
  "duplicate keys": "RAW:{\"cards\":[{\"domain\":\"work\",\"visibility\":\"sensitive\",\"category\":\"nope\",\"category\":\"review\",\"situation\":\"s\",\"judgment\":\"j\",\"rationale\":\"r\",\"confidence\":0.5}]}",
  "exponent confidence": "RAW:{\"cards\":[{\"domain\":\"work\",\"visibility\":\"sensitive\",\"category\":\"review\",\"situation\":\"s\",\"judgment\":\"j\",\"rationale\":\"r\",\"confidence\":5e-1,\"tags\":[]}]}",
};
const text = (value: unknown) => (typeof value === "string" && value.startsWith("RAW:") ? value.slice(4) : JSON.stringify(value));

const scenarios: Scenario[] = [];
for (const [name, value] of Object.entries(outputs)) {
  scenarios.push({ name: `cards: ${name}`, mode: "distill", cards: [text(value)], sensitive: [], merge: [], duplicate: null });
}
const mergeOutputs: Record<string, unknown> = {
  "merge false": { merge: false },
  "merge false extra": { merge: false, card: 1, x: 2 },
  "merge true": { merge: true, card: card({ judgment: "Merged", domain: "hobby", visibility: "public", category: "review" }) },
  "merge string": { merge: "yes" },
  "merge missing": {},
  "merge array": [],
  "merge null": null,
  "merge true no card": { merge: true },
  "merge true bad card": { merge: true, card: card({ category: "x", confidence: 3 }) },
};
for (const [name, value] of Object.entries(mergeOutputs)) {
  scenarios.push({ name: `merge: ${name}`, mode: "distill", cards: [batch(card())], sensitive: ['{"sensitive":false}'], merge: [text(value)], duplicate: card({ judgment: "Old judgment" }) });
}
const sensitiveOutputs = [
  '{"sensitive":false}', '{"sensitive":true,"reason":"private"}', '{"sensitive":false,"reason":3}', '{"sensitive":false,"extra":1}',
  '{"reason":"x"}', "null", "[]", '{"sensitive":"false"}', "not json", '```json\n{"sensitive":false}\n```',
];
for (const output of sensitiveOutputs) {
  scenarios.push({ name: `sensitive: ${output}`, mode: "distill", cards: [batch(card({ visibility: "public" }))], sensitive: [output], merge: [], duplicate: null });
}
scenarios.push(
  { name: "public merged then flagged", mode: "distill", cards: [batch(card({ visibility: "public" }))], sensitive: ['{"sensitive":false}', '{"sensitive":true}'], merge: [JSON.stringify({ merge: true, card: card({ visibility: "public", rationale: "merged" }) })], duplicate: card() },
  { name: "retry then valid", mode: "distill", cards: [batch(card({ category: "quality" })), "not json", batch(card({ category: "general" }))], sensitive: [], merge: [], duplicate: null },
  { name: "sensitive backend fails", mode: "distill", cards: [batch(card({ visibility: "public" }))], sensitive: [], merge: [], duplicate: null },
  { name: "two cards", mode: "distill", cards: [batch(card(), card({ judgment: "Second", tags: [] }))], sensitive: [], merge: [], duplicate: null },
  { name: "discarded", mode: "discarded", cards: [batch(card(), card({ visibility: "public", judgment: "Second" }))], sensitive: ['{"sensitive":true}'], merge: [], duplicate: card() },
  { name: "discarded invalid", mode: "discarded", cards: ["[]"], sensitive: [], merge: [], duplicate: null },
);

function cloneOf(value: DistilledCard, id: string): CloneCard {
  return { ...value, id, sourceRef: "memory:old.md#card-001", sourceTier: 1, decidedBy: null, supersededBy: null, retiredAt: null, discardedAt: null, discardReason: null, createdAt: 1, updatedAt: 1 };
}

function normalized(input: CreateCardInput) {
  return {
    domain: input.domain, visibility: input.visibility, category: input.category, situation: input.situation, judgment: input.judgment,
    rationale: input.rationale, tags: input.tags, confidence: input.confidence, sourceRef: input.sourceRef, sourceTier: input.sourceTier,
    discardReason: input.discardReason ?? null,
  };
}

const document: SourceDocument = {
  descriptor: { source: "memory", tier: 1, locator: "fixture.md", mtimeMs: 1, sizeBytes: 10 },
  sourceRef: "memory:fixture.md",
  title: "Fixture",
  content: "A choice and its rationale",
  metadata: {},
};

const cases = [];
for (const scenario of scenarios) {
  const requests: Array<{ purpose: string; systemPrompt: string; prompt: string }> = [];
  const used: Record<string, number> = { cards: 0, "sensitive-check": 0, "merge-check": 0 };
  const queues: Record<string, string[]> = { cards: scenario.cards, "sensitive-check": scenario.sensitive, "merge-check": scenario.merge };
  const llm: DistillLlm = {
    assertReady: async () => {},
    complete: async (request: DistillCompletionRequest) => {
      requests.push({ purpose: request.purpose, systemPrompt: request.systemPrompt, prompt: request.prompt as string });
      const queue = queues[request.purpose]!;
      if (queue.length === 0) throw new Error(`no ${request.purpose} output`);
      const index = Math.min(used[request.purpose]!++, queue.length - 1);
      return queue[index]!;
    },
  };
  const saved: CreateCardInput[] = [];
  const bySourceRef = new Map<string, CloneCard>();
  const superseded: Array<[string, string]> = [];
  const gateway: DistillationCardGateway = {
    findBySourceRef: async (sourceRef) => bySourceRef.get(sourceRef) ?? null,
    findDuplicate: async () => (scenario.duplicate === null ? null : cloneOf(scenario.duplicate, "01OLD")),
    saveChecked: async (input) => {
      saved.push(input);
      const stored = cloneOf(input, `01TEST${saved.length}`);
      bySourceRef.set(input.sourceRef, stored);
      return stored;
    },
    replaceChecked: async (input, cardId) => {
      saved.push(input);
      const stored = cloneOf(input, `01TEST${saved.length}`);
      bySourceRef.set(input.sourceRef, stored);
      superseded.push([cardId, stored.id]);
      return stored;
    },
  };
  const warnings: string[] = [];
  const notified: string[] = [];
  const service = new DistillationService({
    cardGateway: gateway,
    categoryNames: ["impl-design", "review", "general"],
    llm,
    prompt: "extract",
    publicCardGate: new LlmPublicCardGate(llm, { warningSink: (message) => warnings.push(message) }),
    savedCardSink: { onCardSaved: (stored) => notified.push(stored.id) },
  });
  let outcome: Record<string, unknown>;
  try {
    outcome = { result: scenario.mode === "distill" ? await service.distill(document) : await service.distillDiscarded(document, "ended-session") };
  } catch (error) {
    outcome = { error: (error as Error).message };
  }
  cases.push({ ...scenario, requests, saved: saved.map(normalized), superseded, warnings, notified, ...outcome });
}
writeFileSync(target, `${JSON.stringify(cases, null, 2)}\n`);
