// C++ 版の実行ファイルを本物のプロセスで起こして、日本語のフォルダ・引数・出力と、起動から停止までを確かめる。
//   node native/tests/tools/process-smoke.mjs <genius の実行ファイル> [--keep]
//   GENIUS_DATABASE_URL に **空の試験用の DB** (PostgreSQL 16 以上 + pgvector) を渡すと、移行・埋め込み・サーバ・検索・MCP・停止まで見る。
//   無ければ DB の要る所は skip と出す。空でない DB は migrate-data が断るので、既にあるデータは書き換えない。
// Ollama はこのスクリプトの中の偽物を使い、claude CLI・Memoria・Concordia・Elegantia には繋がない。ポートは空いているものを使う。
// Node 22.13 以上だけで動く (npm の依存は要らない)。設定と DB は一時フォルダに作り、終わったら消す (--keep で残す)。
import { spawn } from "node:child_process";
import { existsSync, mkdirSync, mkdtempSync, openSync, readFileSync, rmSync, writeFileSync } from "node:fs";
import { createServer } from "node:http";
import { createServer as createTcpServer } from "node:net";
import { tmpdir } from "node:os";
import { join, resolve } from "node:path";
import { fileURLToPath } from "node:url";
import { setTimeout as sleep } from "node:timers/promises";

const [exeArgument, ...flags] = process.argv.slice(2);
if (exeArgument === undefined) throw new Error("usage: process-smoke.mjs <genius executable> [--keep]");
const exe = resolve(exeArgument);
if (!existsSync(exe)) throw new Error(`no such file: ${exe}`);
const windows = process.platform === "win32";
const databaseUrl = process.env.GENIUS_DATABASE_URL ?? "";
// 設定を上書きする GENIUS_* (GENIUS_DATA_DIR など) が窓に残っていても、本番のフォルダやポートへ向かないように外す
for (const name of Object.keys(process.env)) {
  if (/^GENIUS_/i.test(name) && name.toUpperCase() !== "GENIUS_DATABASE_URL") delete process.env[name];
}
const root = mkdtempSync(join(tmpdir(), "genius-smoke-"));
const folder = join(root, "試験 フォルダ");
mkdirSync(folder);

let failed = 0;
function report(status, name, detail = "") {
  if (status === "FAIL") failed += 1;
  console.log(`${status.padEnd(4)} ${name}${detail === "" ? "" : `: ${detail}`}`);
}
async function check(name, body) {
  const started = performance.now();
  try {
    const detail = (await body()) ?? "";
    report("ok", name, `${detail}${detail === "" ? "" : ", "}${Math.round(performance.now() - started)} ms`);
    return true;
  } catch (error) {
    report("FAIL", name, error.message);
    return false;
  }
}
function expect(condition, message) {
  if (!condition) throw new Error(message);
}

// 文から決まる 1024 次元のベクトル。同じ 2 文字の並びを多く含む文ほど近い
function vectorOf(text) {
  const vector = new Array(1024).fill(0);
  const characters = [...text];
  for (let index = 0; index + 1 < characters.length; index += 1) {
    vector[(characters[index].codePointAt(0) * 31 + characters[index + 1].codePointAt(0)) % 1024] += 1;
  }
  const length = Math.hypot(...vector) || 1;
  return vector.map((value) => value / length);
}
const ollama = createServer((request, response) => {
  const chunks = [];
  request.on("data", (chunk) => chunks.push(chunk));
  request.on("end", () => {
    response.setHeader("content-type", "application/json");
    if (request.url === "/api/tags") {
      response.end(JSON.stringify({ models: [{ name: "smoke-embed:latest" }, { name: "smoke-llm:latest" }] }));
    } else if (request.url === "/api/embed") {
      const { model, input } = JSON.parse(Buffer.concat(chunks).toString("utf8"));
      response.end(JSON.stringify({ model, embeddings: input.map(vectorOf) }));
    } else if (request.url === "/api/chat") {
      response.end(JSON.stringify({ message: { role: "assistant", content: "OK" } })); // 起動時の応答の確認だけに使われる
    } else {
      response.statusCode = 404;
      response.end("{}");
    }
  });
});
async function listen(server) {
  await new Promise((done, fail) => server.once("error", fail).listen(0, "127.0.0.1", done));
  return server.address().port;
}

// サーバは固定のポートで待ち受けるので、空いている番号を先に 1 つ取って返す
const probe = createTcpServer();
const port = await listen(probe);
await new Promise((done) => probe.close(done));
const ollamaUrl = `http://127.0.0.1:${await listen(ollama)}`;
const memory = join(folder, "メモ");
mkdirSync(memory);
// cpSync は使わない (Windows の Node 22 で、日本語のフォルダへ写したはずのものがそこに無かった)
mkdirSync(join(folder, "prompts"));
writeFileSync(join(folder, "prompts", "distill.md"), readFileSync(fileURLToPath(new URL("../../../prompts/distill.md", import.meta.url))));
writeFileSync(join(folder, "genius.config.json"), JSON.stringify({
  port,
  server: { bindHost: "127.0.0.1", allowedOrigins: [] },
  dataDir: "./データ",
  embedding: { baseUrl: ollamaUrl, model: "smoke-embed", dim: 1024, numGpu: null, keepAlive: null },
  distill: { backend: "ollama", model: "haiku", sensitiveCheckModel: "haiku", ollamaModel: "smoke-llm" },
  classifier: { backend: "distill-llm", apiKey: null, model: null, baseUrl: null, timeoutMs: 10000, contradictionThreshold: 0.6 },
  notify: { concordiaBaseUrl: null },
  questions: {
    enabled: false, maxPerRun: 5, maxOpen: 20, lowConfidenceBelow: 0.5, retrievalMissBelow: 0.5,
    discordEnabled: false, deciderDiscordUserId: null,
  },
  contradiction: { situationSimilarityMin: 0.85, judgmentSimilarityMax: 0.5 },
  queryLog: { enabled: true, retentionDays: 30 },
  feedback: { minimumPoor: 3, poorRatio: 0.6 },
  outcome: { followupEnabled: false, followupDelayDays: 14, followupWindowDays: 7, maxPerRun: 3 },
  cardGroupCache: { hotThreshold: 2, maxEntries: 64 },
  elegantia: { enabled: false, catalogPath: null, threshold: 0.7, timeoutMs: 10000, maxPerRun: 50 },
  sources: {
    memoryDir: memory, sessionLogsDir: null, channelArchivesDir: null, reviewDir: null,
    claudeProjectsDir: null, codexSessionsDir: null, memoriaBaseUrl: null,
  },
}, null, 2));

// 偽の Ollama がこのプロセスにいるので、同期の spawnSync は使えない
function genius(args, input) {
  return new Promise((done, fail) => {
    const child = spawn(exe, args, { cwd: folder, windowsHide: true });
    const out = [];
    const err = [];
    child.stdout.on("data", (chunk) => out.push(chunk));
    child.stderr.on("data", (chunk) => err.push(chunk));
    child.once("error", fail);
    child.once("close", (code) =>
      done({ code, out: Buffer.concat(out).toString("utf8"), err: Buffer.concat(err).toString("utf8") }));
    child.stdin.end(input ?? "");
    setTimeout(() => child.kill(), 120_000).unref();
  });
}
async function succeed(args, input) {
  const result = await genius(args, input);
  expect(result.code === 0, `${args[0]} ended with ${result.code}: ${result.err.trim()}`);
  return result.out;
}

const cards = [
  ["smoke-1", "会議の日程を決めるとき", "午前中に置く", "午後は集中して作業する"],
  ["smoke-2", "レビューで名前が長いとき", "短くするより意味を残す", "読む人が迷わない"],
  ["smoke-3", "夜に障害の連絡が来たとき", "先に影響の広さを確かめる 😀", "直す順番が決まる"],
];
const source = join(folder, "データ", "genius.db");

// PowerShell に頼む。このプロセスには偽の Ollama がいるので、待つ間も止めない (spawnSync を使わない)
function powershell(script, env = {}) {
  return new Promise((done, fail) => {
    const encoded = Buffer.from(script, "utf16le").toString("base64");
    // 出力の管は渡さない (起こしたサーバに引き継がれて、終わりを待てなくなる)
    const child = spawn("powershell", ["-NoProfile", "-EncodedCommand", encoded], { stdio: "ignore", windowsHide: true, env: { ...process.env, ...env } });
    child.once("error", fail);
    child.once("exit", done);
  });
}

async function startServer() {
  const log = join(folder, "serve.log");
  let pid;
  if (windows) {
    // 自分のコンソールを持たせる (Ctrl+C を、このスクリプトを巻き込まずに送るため)
    const pidFile = join(folder, "serve.pid");
    const code = await powershell(`
$server = Start-Process -FilePath $env:SMOKE_EXE -ArgumentList serve -WorkingDirectory $env:SMOKE_FOLDER -RedirectStandardError $env:SMOKE_LOG -WindowStyle Hidden -PassThru
[System.IO.File]::WriteAllText($env:SMOKE_PID, [string]$server.Id)
`, { SMOKE_EXE: exe, SMOKE_FOLDER: folder, SMOKE_LOG: log, SMOKE_PID: pidFile });
    pid = existsSync(pidFile) ? Number(readFileSync(pidFile, "utf8")) : Number.NaN;
    expect(code === 0 && Number.isInteger(pid) && pid > 0, `could not start the server (powershell exit ${code})`);
  } else {
    pid = spawn(exe, ["serve"], { cwd: folder, stdio: ["ignore", "ignore", openSync(log, "w")] }).pid;
  }
  return { pid, log: () => (existsSync(log) ? readFileSync(log, "utf8") : "") };
}
function running(pid) {
  try {
    process.kill(pid, 0);
    return true;
  } catch {
    return false;
  }
}
async function sendCtrlC(pid) {
  if (!windows) {
    process.kill(pid, "SIGINT");
    return;
  }
  const code = await powershell(`
$api = Add-Type -PassThru -Name Console -Namespace Smoke -MemberDefinition @'
[DllImport("kernel32.dll", SetLastError = true)] public static extern bool FreeConsole();
[DllImport("kernel32.dll", SetLastError = true)] public static extern bool AttachConsole(uint pid);
[DllImport("kernel32.dll", SetLastError = true)] public static extern bool SetConsoleCtrlHandler(System.IntPtr handler, bool add);
[DllImport("kernel32.dll", SetLastError = true)] public static extern bool GenerateConsoleCtrlEvent(uint kind, uint group);
'@
[void]$api::FreeConsole()
if (-not $api::AttachConsole(${pid})) { exit 2 }
[void]$api::SetConsoleCtrlHandler([System.IntPtr]::Zero, $true)
if (-not $api::GenerateConsoleCtrlEvent(0, 0)) { exit 3 }
Start-Sleep -Milliseconds 500
`);
  expect(code === 0, `could not send Ctrl+C (powershell exit ${code})`);
}
async function get(path) {
  const response = await fetch(`http://127.0.0.1:${port}${path}`, { signal: AbortSignal.timeout(10_000) });
  return { status: response.status, body: await response.text() };
}

async function withDatabase() {
  let DatabaseSync;
  try {
    ({ DatabaseSync } = await import("node:sqlite"));
  } catch {
    return report("skip", "PostgreSQL の確認", "node:sqlite が無い (Node 22.13 以上が要る)");
  }
  const database = new DatabaseSync(source);
  const insert = database.prepare(`INSERT INTO clone_cards(id, domain, visibility, situation, judgment, rationale, tags, source_ref,
    source_tier, confidence, category, created_at, updated_at) VALUES (?, 'work', 'public', ?, ?, ?, '["試験"]', ?, 1, 0.8, 'general', 1, 1)`);
  for (const [id, situation, judgment, rationale] of cards) insert.run(id, situation, judgment, rationale, `smoke:${id}`);
  database.close();

  const moved = await check("データの移行 (migrate-data)", async () => {
    const result = JSON.parse(await succeed(["migrate-data", "--from", source]));
    const table = result.tables.find(({ table: name }) => name === "clone_cards");
    expect(table.source === cards.length && table.target === cards.length, JSON.stringify(table));
    return `${result.tables.length} 個の表`;
  });
  if (!moved) return;
  await check("埋め込みの作り直し (reembed)", async () => {
    const result = JSON.parse(await succeed(["reembed", "--model", "smoke-embed"]));
    expect(result.cardsReembedded === cards.length, JSON.stringify(result));
  });

  const server = await startServer();
  try {
    const up = await check("起動 (/healthz・/readyz)", async () => {
      for (let attempt = 0; ; attempt += 1) {
        expect(running(server.pid), `the server ended: ${server.log().trim()}`);
        const healthy = await get("/healthz").then(({ status }) => status === 200, () => false);
        if (healthy) break;
        expect(attempt < 120, `no answer from /healthz: ${server.log().trim()}`);
        await sleep(250);
      }
      const ready = await get("/readyz");
      expect(ready.status === 200, `readyz ${ready.status}: ${ready.body}`);
    });
    if (!up) return;
    await check("日本語の検索 (引数と出力)", async () => {
      const out = await succeed(["query", "夜に障害の連絡が来た", "-k", "1"]);
      expect(out.includes("smoke-3") && out.includes("先に影響の広さを確かめる 😀"), `unexpected answer: ${out.trim()}`);
    });
    await check("統計 (stats)", async () => {
      const out = await succeed(["stats"]);
      expect(JSON.parse(out).total === cards.length, out.trim());
    });
    await check("MCP (initialize・tools/list)", async () => {
      const messages = [
        { jsonrpc: "2.0", id: 1, method: "initialize", params: { protocolVersion: "2025-06-18", capabilities: {}, clientInfo: { name: "smoke", version: "1" } } },
        { jsonrpc: "2.0", method: "notifications/initialized" },
        { jsonrpc: "2.0", id: 2, method: "tools/list" },
      ];
      const lines = (await succeed(["mcp"], messages.map((message) => `${JSON.stringify(message)}\n`).join(""))).trim().split("\n");
      const tools = JSON.parse(lines.at(-1)).result.tools;
      expect(lines.length === 2 && tools.length > 0, lines.join(" "));
      return `${tools.length} 個の道具`;
    });
    await check("停止 (Ctrl+C で [shutdown])", async () => {
      await sendCtrlC(server.pid);
      for (let attempt = 0; running(server.pid); attempt += 1) {
        expect(attempt < 80, "still running 20 s after Ctrl+C");
        await sleep(250);
      }
      expect(server.log().includes("[shutdown] SIGINT"), `no shutdown line: ${server.log().trim()}`);
    });
  } finally {
    // このスクリプトが起こしたサーバだけを片付ける
    if (running(server.pid)) process.kill(server.pid, "SIGKILL");
  }
}

try {
  await check("使い方 (help)", async () => {
    expect((await succeed(["help"])).startsWith("Usage:"), "no usage text");
  });
  await check("日本語の引数の誤り", async () => {
    const result = await genius(["migrate-data", "--from", "無い フォルダ/元.db"]);
    expect(result.code === 1 && result.err.startsWith("Genius data migration failed: "), `${result.code} ${result.err}`);
    const unknown = await genius(["知らない命令"]);
    expect(unknown.code !== 0 && `${unknown.out}${unknown.err}`.includes("知らない命令"), `${unknown.code} ${unknown.out}${unknown.err}`);
  });
  const created = await check("日本語のフォルダの設定と SQLite (migrate)", async () => {
    const result = JSON.parse(await succeed(["migrate"]));
    expect(result.appliedMigrations.length === 13 && existsSync(source), JSON.stringify(result));
  });
  if (databaseUrl === "") report("skip", "PostgreSQL の確認", "GENIUS_DATABASE_URL が無い");
  else if (created) await withDatabase();
} finally {
  ollama.close();
  ollama.closeAllConnections();
  if (flags.includes("--keep")) console.log(`残したフォルダ: ${root}`);
  else rmSync(root, { recursive: true, force: true, maxRetries: 10, retryDelay: 200 });
}
console.log(failed === 0 ? "すべて通った (skip は確かめていない)" : `${failed} 件が失敗`);
process.exitCode = failed === 0 ? 0 : 1;
