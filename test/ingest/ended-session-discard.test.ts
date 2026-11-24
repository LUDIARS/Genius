import { mkdtemp, rm, writeFile } from "node:fs/promises";
import { tmpdir } from "node:os";
import { join } from "node:path";
import { afterEach, describe, expect, it } from "vitest";
import { CardRepository } from "../../src/cards/card-repository.js";
import { openDatabase, type GeniusDatabase } from "../../src/db/database.js";
import { runMigrations } from "../../src/db/migrate.js";
import type { DistillCompletionRequest, DistillLlm } from "../../src/distill/distill-llm.js";
import { DistillationService } from "../../src/distill/distillation-service.js";
import type { PublicCardGate } from "../../src/distill/public-card-gate.js";
import type { EmbeddingClient } from "../../src/embedding/types.js";
import { VectorStore } from "../../src/embedding/vector-store.js";
import { EndedSessionDistiller } from "../../src/ingest/ended-session-distiller.js";
import { findUnansweredTail } from "../../src/ingest/unanswered-tail.js";
import { probeClaudeConcordiaSessionId } from "../../src/readers/claude-session-origin.js";
import { ClaudeJsonlReader } from "../../src/readers/claude-jsonl-reader.js";
import {
  ConcordiaSessionStatusClient,
  type SessionEndState,
  type SessionStatusLookup,
} from "../../src/sessions/concordia-session-status.js";
import { CardService } from "../../src/services/card-service.js";
import { SqliteDistillationCardGateway } from "../../src/services/distillation-card-gateway.js";

const DIMENSION = 1024;
const SESSION_ID = "lictor-11111111-2222-3333-4444-555555555555";
const OTHER_ID = "lictor-99999999-8888-7777-6666-555555555555";

const directories: string[] = [];
const databases: GeniusDatabase[] = [];

afterEach(async () => {
  for (const database of databases.splice(0)) database.close();
  await Promise.all(directories.splice(0).map((d) => rm(d, { recursive: true, force: true })));
});

function environmentRecord(directories: readonly string[]): string {
  return JSON.stringify({
    type: "attachment",
    attachment: {
      type: "environment",
      snapshot: { workingDirectory: "/work/repo", additionalWorkingDirectories: directories },
    },
  });
}

function turn(role: "user" | "assistant", text: string): string {
  return JSON.stringify({ type: role, message: { role, content: text } });
}

const ASK_TEXT = "どちらにしますか?\n```ask\n{\"question\":\"A か B か\",\"options\":[{\"label\":\"A\"},{\"label\":\"B\"}]}\n```";

async function writeTranscript(lines: readonly string[]): Promise<string> {
  const root = await mkdtemp(join(tmpdir(), "genius-ended-session-"));
  directories.push(root);
  await writeFile(join(root, "session.jsonl"), `${lines.join("\n")}\n`, "utf8");
  return root;
}

const lictorDirectory = (id: string) => `C:\\Users\\someone\\.claude\\lictor\\sessions\\${id}`;

/** 末尾の ask を含む部分からは "tail" のカード、それ以外からは "answered" のカードを返す。 */
class ContentAwareLlm implements DistillLlm {
  readonly prompts: string[] = [];
  async assertReady(): Promise<void> {}
  async complete(request: DistillCompletionRequest): Promise<string> {
    if (request.purpose !== "cards") throw new Error(`unexpected purpose ${request.purpose}`);
    let text = "";
    if (typeof request.prompt === "string") text = request.prompt;
    else for await (const chunk of request.prompt) text += chunk;
    this.prompts.push(text);
    const isTail = text.includes("```ask");
    return JSON.stringify({
      cards: [{
        domain: "work",
        visibility: "public",
        category: "review",
        situation: isTail ? "Choosing between A and B" : "Missing input handling",
        judgment: isTail ? "Take A (assistant proposal, unanswered)" : "Fail explicitly",
        rationale: isTail ? "Never confirmed" : "Silent fallback hides bugs",
        tags: [],
        confidence: 0.7,
      }],
    });
  }
}

class FixedEmbedder implements EmbeddingClient {
  readonly model = "fixed";
  readonly dimension = DIMENSION;
  #next = 0;
  async assertReady(): Promise<void> {}
  async embed(texts: readonly string[]): Promise<number[][]> {
    // 別々の点に置き、重複判定で統合が起きないようにする。
    return texts.map(() => {
      const vector = new Array<number>(DIMENSION).fill(0);
      vector[this.#next++ % DIMENSION] = 1;
      return vector;
    });
  }
}

class FixtureSessions implements SessionStatusLookup {
  readonly lookups: string[] = [];
  constructor(private readonly state: SessionEndState) {}
  async lookup(sessionId: string): Promise<SessionEndState> {
    this.lookups.push(sessionId);
    return this.state;
  }
}

const passThroughGate: PublicCardGate = { check: async (card) => card };

async function ingestOnce(root: string, sessions: SessionStatusLookup, warnings: string[] = []) {
  const database = openDatabase(":memory:");
  databases.push(database);
  runMigrations(database);
  const cards = new CardRepository(database);
  const embedder = new FixedEmbedder();
  const service = new CardService(database, cards, embedder, new VectorStore(database, DIMENSION), passThroughGate);
  const inner = new DistillationService({
    cardGateway: new SqliteDistillationCardGateway(database, embedder, service),
    categoryNames: ["review"],
    llm: new ContentAwareLlm(),
    prompt: "distill",
    publicCardGate: passThroughGate,
  });
  const distiller = new EndedSessionDistiller({
    inner,
    sessions,
    warningSink: (message) => warnings.push(message),
  });
  const reader = new ClaudeJsonlReader(root);
  const batch = await reader.listDocuments(null);
  const descriptor = batch.documents[0];
  if (descriptor === undefined) throw new Error("fixture transcript not listed");
  const result = await distiller.distill(await reader.readDocument(descriptor));
  return { result, cards };
}

describe("ingest of transcripts from ended sessions (spec/feature/operations.md §14)", () => {
  it("stores the unanswered tail of an ended session as discarded and keeps the answered part active", async () => {
    const root = await writeTranscript([
      environmentRecord([lictorDirectory(SESSION_ID)]),
      turn("user", "入力が欠けたらどうする?"),
      turn("assistant", "明示的に失敗させます。"),
      turn("user", `親セッション ${OTHER_ID} から: 次の選択をして`),
      turn("assistant", ASK_TEXT),
    ]);
    const sessions = new FixtureSessions({ state: "ended", status: "ended" });

    const { result, cards } = await ingestOnce(root, sessions);

    expect(sessions.lookups).toEqual([SESSION_ID]);
    expect(result.cardsCreated).toBe(1);
    const active = cards.list();
    expect(active.map((card) => card.judgment)).toEqual(["Fail explicitly"]);
    const all = cards.list({ includeDiscarded: true });
    const discarded = all.filter((card) => card.discardedAt !== null);
    expect(discarded).toHaveLength(1);
    expect(discarded[0]).toMatchObject({
      judgment: "Take A (assistant proposal, unanswered)",
      discardReason: "ended-session",
    });
  });

  it("does not discard anything when Concordia cannot confirm the session ended", async () => {
    const root = await writeTranscript([
      environmentRecord([lictorDirectory(SESSION_ID)]),
      turn("user", "次の選択をして"),
      turn("assistant", ASK_TEXT),
    ]);
    const warnings: string[] = [];

    const { cards } = await ingestOnce(
      root,
      new FixtureSessions({ state: "unknown", reason: "Concordia unreachable: ECONNREFUSED" }),
      warnings,
    );

    expect(cards.count({ includeDiscarded: true })).toBe(1);
    expect(cards.count()).toBe(1);
    expect(warnings.join("\n")).toContain("could not be confirmed as ended");
  });

  it("does not discard while the session is still live", async () => {
    const root = await writeTranscript([
      environmentRecord([lictorDirectory(SESSION_ID)]),
      turn("user", "次の選択をして"),
      turn("assistant", ASK_TEXT),
    ]);
    const { cards } = await ingestOnce(root, new FixtureSessions({ state: "live", status: "active" }));
    expect(cards.count()).toBe(1);
    expect(cards.count({ includeDiscarded: true })).toBe(1);
  });

  it("does not ask Concordia when the ask was answered", async () => {
    const root = await writeTranscript([
      environmentRecord([lictorDirectory(SESSION_ID)]),
      turn("assistant", ASK_TEXT),
      turn("user", "A"),
      turn("assistant", "A で進めます。"),
    ]);
    const sessions = new FixtureSessions({ state: "ended", status: "ended" });
    const { cards } = await ingestOnce(root, sessions);
    expect(sessions.lookups).toEqual([]);
    expect(cards.count({ includeDiscarded: true })).toBe(cards.count());
  });
});

describe("findUnansweredTail", () => {
  it("only counts an ask after the last user turn", async () => {
    await expect(findUnansweredTail(stream(["[user]\nq\n", "[assistant]\nplain\n"]))).resolves.toBeNull();
    await expect(findUnansweredTail(stream(["[user]\nq\n", `[assistant]\n${ASK_TEXT}\n`])))
      .resolves.toEqual({ lastUserTurnIndex: 0, turnCount: 2 });
    await expect(findUnansweredTail(stream([`[assistant]\n${ASK_TEXT}\n`, "[user]\nA\n"])))
      .resolves.toBeNull();
  });
});

describe("probeClaudeConcordiaSessionId", () => {
  it("reads the Lictor session directory from the environment record, never from message text", async () => {
    const root = await writeTranscript([
      turn("user", `親セッション ${OTHER_ID} から`),
      environmentRecord(["/tmp/other", lictorDirectory(SESSION_ID)]),
    ]);
    await expect(probeClaudeConcordiaSessionId(join(root, "session.jsonl"))).resolves.toBe(SESSION_ID);
  });

  it("returns null when no environment record or more than one session is named", async () => {
    const none = await writeTranscript([turn("user", `${OTHER_ID}`)]);
    await expect(probeClaudeConcordiaSessionId(join(none, "session.jsonl"))).resolves.toBeNull();
    const two = await writeTranscript([
      environmentRecord([lictorDirectory(SESSION_ID)]),
      environmentRecord([lictorDirectory(OTHER_ID)]),
    ]);
    await expect(probeClaudeConcordiaSessionId(join(two, "session.jsonl"))).resolves.toBeNull();
  });
});

describe("ConcordiaSessionStatusClient", () => {
  function client(respond: () => Promise<Response>) {
    return new ConcordiaSessionStatusClient({
      baseUrl: "http://127.0.0.1:11111",
      fetch: (async () => respond()) as typeof fetch,
    });
  }
  const json = (status: number, body: unknown) =>
    async () => new Response(JSON.stringify(body), { status, headers: { "content-type": "application/json" } });

  it("maps terminal statuses to ended and the rest to live", async () => {
    for (const status of ["ended", "lost", "abandoned"]) {
      await expect(client(json(200, { session: { status } })).lookup(SESSION_ID))
        .resolves.toEqual({ state: "ended", status });
    }
    await expect(client(json(200, { session: { status: "active" } })).lookup(SESSION_ID))
      .resolves.toEqual({ state: "live", status: "active" });
  });

  it("treats unreachable, unknown sessions, and odd answers as unknown", async () => {
    const unreachable = client(async () => { throw new Error("ECONNREFUSED"); });
    await expect(unreachable.lookup(SESSION_ID)).resolves.toMatchObject({ state: "unknown" });
    await expect(client(json(404, { error: "not_found" })).lookup(SESSION_ID))
      .resolves.toMatchObject({ state: "unknown" });
    await expect(client(json(500, {})).lookup(SESSION_ID)).resolves.toMatchObject({ state: "unknown" });
    await expect(client(json(200, { session: {} })).lookup(SESSION_ID))
      .resolves.toMatchObject({ state: "unknown" });
    await expect(client(json(200, { session: { status: "ended" } })).lookup("../etc"))
      .resolves.toMatchObject({ state: "unknown" });
  });

  it("refuses a non-loopback Concordia base URL", () => {
    expect(() => new ConcordiaSessionStatusClient({ baseUrl: "http://example.com" })).toThrow();
  });
});

async function* stream(turns: readonly string[]): AsyncGenerator<string> {
  yield* turns;
}
