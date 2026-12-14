// Node 版の URL 検査 (src/config/loopback-url.ts / allowed-origin.ts) に url_cases.txt の入力を通し、
// 結果を JSON で書く。C++ 版の gn.config.url_compat がこれと突き合わせる
//   tsx native/tests/tools/url-cases.ts <url_cases.txt> <out.json>
import { readFileSync, writeFileSync } from "node:fs";
import { normalizeAllowedOrigin } from "../../../src/config/allowed-origin.js";
import { normalizeLoopbackHttpUrl } from "../../../src/config/loopback-url.js";

type Outcome = { ok: true; value: string } | { ok: false; error: string };

function attempt(run: () => string): Outcome {
  try {
    return { ok: true, value: run() };
  } catch (error) {
    return { ok: false, error: error instanceof Error ? error.message : String(error) };
  }
}

const [casesPath, outPath] = process.argv.slice(2);
if (casesPath === undefined || outPath === undefined) {
  throw new Error("usage: url-cases.ts <url_cases.txt> <out.json>");
}
const inputs = readFileSync(casesPath, "utf8")
  .split(/\r?\n/)
  .filter((line) => line !== "" && !line.startsWith("#"));
const results = inputs.map((input) => ({
  input,
  loopback: attempt(() => normalizeLoopbackHttpUrl(input, "url")),
  origin: attempt(() => normalizeAllowedOrigin(input, "url")),
}));
writeFileSync(outPath, `${JSON.stringify(results, null, 1)}\n`, "utf8");
