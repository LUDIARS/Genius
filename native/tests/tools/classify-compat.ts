// TextLlmClassifier の Node 版と C++ 版の互換 (spec/plan/cpp-port.md の W3c)。
//   npx tsx native/tests/tools/classify-compat.ts <出力先の .json>
// 出力を決めた偽の LLM で本物の TextLlmClassifier を動かし、LLM への依頼 (system prompt と本文)・判定か失敗の文面を書き出す。
// C++ 版 (native/tests/classify/classify_compat_test.cpp) が同じ入力で同じものを出すかを比べる。
import { writeFileSync } from "node:fs";

import type { ChoiceRequest, ClassifyPurpose, NoulRequest } from "../../../src/classify/classifier.js";
import { TextLlmClassifier } from "../../../src/classify/text-llm-classifier.js";
import type { DistillLlm } from "../../../src/distill/distill-llm.js";

const [target] = process.argv.slice(2);
if (target === undefined) throw new Error("usage: classify-compat.ts <output.json>");

interface Scenario {
  name: string;
  kind: "noul" | "choice";
  purpose: ClassifyPurpose;
  instructions: string;
  evidence: Record<string, unknown>;
  criteria: { true?: string; false?: string } | null;
  // [名前, 説明] の並び。Object.fromEntries で JS のオブジェクトにする (同じ名前は後が勝つ・index の名前が先)
  labels: Array<[string, string | null]>;
  outputs: string[];
}

const evidence = { situation: "When two paths are viable", nested: { tags: ["a", "😀"], n: 0.1 }, "10": "index key" };
const noulOutputs: Record<string, string> = {
  "yes": '{"yes":true,"reason":"same"}',
  "no": '{"yes":false}',
  "reason padded": '{"yes":true,"reason":"  ok  "}',
  "reason too long": JSON.stringify({ yes: true, reason: "x".repeat(2_001) }),
  "reason long after trim": JSON.stringify({ yes: true, reason: ` ${"x".repeat(2_000)} ` }),
  "reason number": '{"yes":true,"reason":1}',
  "extra key": '{"yes":true,"why":"x"}',
  "yes string": '{"yes":"true"}',
  "missing yes": '{"reason":"x"}',
  "array": "[true]",
  "fenced": '```json\n{"yes":false}\n```',
  "broken": "{yes:true}",
};
const choiceOutputs: Record<string, string> = {
  "valid": '{"label":"workflow"}',
  "index label": '{"label":"10"}',
  "off vocabulary": '{"label":"quality"}',
  "padded": '{"label":" workflow "}',
  "extra key": '{"label":"workflow","confidence":0.9}',
  "number": '{"label":10}',
  "missing": "{}",
  "prose": 'I pick {"label":"impl-design"} because',
};
const labels: Array<[string, string | null]> = [["workflow", "process decisions"], ["impl-design", null], ["10", "ten"], ["2", null], ["workflow", "overridden description"]];

const scenarios: Scenario[] = [];
for (const [name, output] of Object.entries(noulOutputs)) {
  scenarios.push({ name: `noul: ${name}`, kind: "noul", purpose: "contradiction-check", instructions: "Are these incompatible?", evidence, criteria: { true: "they conflict", false: "they agree" }, labels: [], outputs: [output] });
}
scenarios.push(
  { name: "noul: no criteria", kind: "noul", purpose: "quality-route", instructions: "Is this an antipattern?", evidence: {}, criteria: null, labels: [], outputs: ['{"yes":true}'] },
  { name: "noul: only false criterion", kind: "noul", purpose: "quality-route", instructions: "Is it?", evidence: { a: 1 }, criteria: { false: "not at all" }, labels: [], outputs: ['{"yes":false}'] },
  { name: "noul: retry then valid", kind: "noul", purpose: "contradiction-check", instructions: "Q", evidence, criteria: null, labels: [], outputs: ['{"yes":"x"}', '{"yes":true,"extra":1}', '{"yes":false}'] },
);
for (const [name, output] of Object.entries(choiceOutputs)) {
  scenarios.push({ name: `choice: ${name}`, kind: "choice", purpose: "categorize", instructions: "Pick a category.", evidence, criteria: null, labels, outputs: [output] });
}
scenarios.push(
  { name: "choice: no labels", kind: "choice", purpose: "seat-classify", instructions: "Pick.", evidence, criteria: null, labels: [], outputs: ['{"label":"x"}'] },
  { name: "choice: retry then valid", kind: "choice", purpose: "seat-classify", instructions: "Pick.", evidence, criteria: null, labels, outputs: ['{"label":"nope"}', '{"label":"2"}'] },
);

const cases = [];
for (const scenario of scenarios) {
  const requests: Array<{ purpose: string; systemPrompt: string; prompt: string }> = [];
  let index = 0;
  const llm: DistillLlm = {
    assertReady: async () => {},
    complete: async (request) => {
      requests.push({ purpose: request.purpose, systemPrompt: request.systemPrompt, prompt: request.prompt as string });
      return scenario.outputs[Math.min(index++, scenario.outputs.length - 1)]!;
    },
  };
  const classifier = new TextLlmClassifier(llm);
  const base = { purpose: scenario.purpose, instructions: scenario.instructions, evidence: scenario.evidence, disclosure: "local-only" as const };
  let outcome: Record<string, unknown>;
  try {
    if (scenario.kind === "noul") {
      const request: NoulRequest = { ...base, threshold: 0.6, ...(scenario.criteria === null ? {} : { criteria: scenario.criteria }) };
      outcome = { result: await classifier.noul(request) };
    } else {
      const request: ChoiceRequest = { ...base, labels: Object.fromEntries(scenario.labels) };
      outcome = { result: await classifier.choice(request) };
    }
  } catch (error) {
    outcome = { error: `${(error as Error).name}: ${(error as Error).message}` };
  }
  cases.push({ ...scenario, requests, ...outcome });
}
writeFileSync(target, `${JSON.stringify(cases, null, 2)}\n`);
