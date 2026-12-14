// json-completion (requestValidatedJson) の Node 版と C++ 版の互換 (spec/plan/cpp-port.md の W3)。
//   npx tsx native/tests/tools/json-completion-compat.ts <出力先の .json>
// LLM の出力の並びを決めた偽の LLM に渡し、取り出せた値・失敗の文面・頼み直しの system prompt を書き出す。
// C++ 版 (native/tests/distill/json_completion_compat_test.cpp) が同じ入力で同じ結果を出すかを比べる。
// スキーマは test/distill/json-completion.test.ts と同じ 2 つ (C++ 側は native/tests/distill/test_schemas.hpp)。
import { writeFileSync } from "node:fs";
import { z, type ZodType } from "zod";

import { requestValidatedJson } from "../../../src/distill/json-completion.js";
import type { DistillLlm } from "../../../src/distill/distill-llm.js";

const [target] = process.argv.slice(2);
if (target === undefined) throw new Error("usage: json-completion-compat.ts <output.json>");

const schemas: Record<"ids" | "category", ZodType<unknown>> = {
  ids: z.object({ cards: z.array(z.object({ id: z.string() })) }),
  category: z.object({ cards: z.array(z.object({ category: z.enum(["impl-design", "review", "general"]) })) }),
};

const single = [
  '{"cards":[]}', "```json\n{\"cards\":[{\"id\":\"a\"}]}\n```", "```JSON {\"cards\":[]} ```", "```Json\t\n{\"cards\":[]}\u3000```",
  "``` {\"cards\":[{\"id\":\"f\"}]} ```", "```jsonx\n{\"cards\":[]}\n```", "```json```", "``````", "```json\n```\n{\"cards\":[]}",
  "```\n```json\n{\"cards\":[]}\n```", "intro ```json\n{\"cards\": [}\n``` then {\"cards\":[{\"id\":\"g\"}]}", "```json\n{\"cards\":[]}",
  "Result [see notes]:\n{\"cards\":[{\"id\":\"c\"}]}\nDone.", "{\"cards\":[{\"id\":\"d\"}]}\n\nUse {} when empty.",
  "Result:\n{\"cards\":[{\"id\":\"} not the end \\\" either\"}]}\nDone.", "[1,2] then {\"cards\":[]}", "{\"cards\":[1]} and [\"x\"]",
  "\ufeff  {\"cards\":[]}  \u3000", "\r\n{\"cards\":[{\"id\":\"crlf\"}]}\r\n", "not json at all", "", "   ", "{", "[", "{\"cards\": [1 2]}",
  "{\"cards\":[{\"id\":123,\"leak\":\"x\"}]}", "{\"cards\":\"x\"}", "[]", "null", "\"text\"", "{\"cards\":[{\"id\":\"a\",\"extra\":1}]}",
  "{\"cards\":[{\"category\":\"review\",\"more\":true}]}", "{\"cards\":[{\"category\":\"quality\"},{\"category\":\"security\"}]}",
  "{\"cards\":[{\"category\":1},{\"category\":null},{},{\"category\":\"x\"},{\"category\":\"y\"},{\"category\":\"z\"}]}",
  "{\"cards\":[\"x\",{\"id\":\"ok\"}]}", "{\"a\":\"\\\"{\\\"\",\"cards\":[]} trailing }", "noise { \"cards\" : [ ] } noise", "😀 ```json\n{\"cards\":[{\"id\":\"😀\"}]}\n``` 😀",
  "{\"cards\":[]}}", "{ ```json\n{\"cards\":[{\"id\":\"fence-only\"}]}\n```", "{ ```\n{\"cards\":[]}\n```", "{{\"cards\":[]}", "```json\n{\"cards\":[]}\n``` and ```json\n{\"cards\":[{\"id\":\"second\"}]}\n```",
];
// 対になっていないサロゲート (\ud800) は入れない: C++ 版は U+FFFD にする (計画の 4.6 の意図した差)
const sequences: string[][] = [
  ...single.map((output) => [output]),
  ['{"cards":[{"category":"quality"}]}', '{"cards":[{"category":"review"}]}'],
  ["not json", '{"cards":[{"id":"a"}]}'],
  ['{"cards":[{"category":"quality"}]}', "not json", '{"cards":[{"category":"general"}]}'],
  ['{"cards":[{"id":1}]}', "{", '{"cards":"x"}'],
];

const cases = [];
for (const outputs of sequences) {
  for (const schemaName of ["ids", "category"] as const) {
    const prompts: string[] = [];
    let index = 0;
    const llm: DistillLlm = {
      assertReady: async () => {},
      complete: async (request) => {
        prompts.push(request.systemPrompt);
        return outputs[Math.min(index++, outputs.length - 1)]!;
      },
    };
    let outcome: Record<string, unknown>;
    try {
      const value = await requestValidatedJson(llm, { purpose: "cards", systemPrompt: "Return JSON only.", prompt: "synthetic input" }, schemas[schemaName]);
      outcome = { result: JSON.stringify(value) };
    } catch (error) {
      outcome = { error: (error as Error).message };
    }
    cases.push({ outputs, schema: schemaName, prompts, ...outcome });
  }
}
writeFileSync(target, JSON.stringify(cases, null, 2));
