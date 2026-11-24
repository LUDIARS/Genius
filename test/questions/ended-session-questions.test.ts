import { afterEach, describe, expect, it } from "vitest";
import type { ApiServices } from "../../src/api/contracts.js";
import { CardRepository } from "../../src/cards/card-repository.js";
import { openDatabase, type GeniusDatabase } from "../../src/db/database.js";
import { runMigrations } from "../../src/db/migrate.js";
import { MIGRATIONS } from "../../src/db/migrations/index.js";
import type { DistillLlm } from "../../src/distill/distill-llm.js";
import { DiscordQuestionRelay } from "../../src/questions/discord-question-relay.js";
import { EndedSessionQuestionSweeper } from "../../src/questions/ended-session-question-sweeper.js";
import { QuestionAnswerService } from "../../src/questions/question-answer-service.js";
import {
  QuestionDiscardedError,
  QuestionNotOpenError,
  QuestionQueueRepository,
} from "../../src/questions/question-queue-repository.js";
import {
  QuestionCapacityError,
  QuestionRepository,
} from "../../src/questions/question-repository.js";
import type { QuestionTarget } from "../../src/questions/types.js";
import type {
  SessionEndState,
  SessionStatusLookup,
} from "../../src/sessions/concordia-session-status.js";
import type { SessionOriginResolver } from "../../src/sessions/transcript-session-origins.js";

const databases: GeniusDatabase[] = [];

afterEach(() => {
  for (const database of databases.splice(0)) database.close();
});

function database(): GeniusDatabase {
  const db = openDatabase(":memory:");
  databases.push(db);
  runMigrations(db);
  return db;
}

function seedCard(db: GeniusDatabase, id: string, sourceRef: string): void {
  new CardRepository(db, { idFactory: () => id }).create({
    domain: "work",
    visibility: "sensitive",
    category: "review",
    situation: `${id} situation`,
    judgment: `${id} judgment`,
    rationale: `${id} rationale`,
    tags: [],
    confidence: 0.3,
    sourceRef,
    sourceTier: 2,
  });
}

let questionSeq = 0;
function seedQuestion(db: GeniusDatabase, targets: QuestionTarget[], maxOpen = 10): string {
  const repository = new QuestionRepository(db, { idFactory: () => `Q${++questionSeq}` });
  return repository.createOpen({
    question: "この場面ではどう判断しますか?",
    context: "確信度が低い",
    category: "review",
    domain: "work",
    visibility: "sensitive",
    gapKind: "low-confidence",
    targets,
  }, maxOpen).id;
}

/** sourceRef の locator 部分に session id を埋めたフィクスチャ用の解決器。 */
class FixtureOrigins implements SessionOriginResolver {
  async sessionIdForSourceRef(sourceRef: string): Promise<string | null> {
    const match = /^claude-jsonl:(lictor-[a-z0-9-]+)\//.exec(sourceRef);
    return match?.[1] ?? null;
  }
}

class FixtureSessions implements SessionStatusLookup {
  readonly lookups: string[] = [];
  constructor(private readonly states: Record<string, SessionEndState>) {}
  async lookup(sessionId: string): Promise<SessionEndState> {
    this.lookups.push(sessionId);
    return this.states[sessionId] ?? { state: "unknown", reason: "fixture: Concordia unreachable" };
  }
}

function sweeper(db: GeniusDatabase, sessions: SessionStatusLookup, warnings: string[] = []) {
  return new EndedSessionQuestionSweeper({
    queue: new QuestionQueueRepository(db),
    cards: new CardRepository(db),
    origins: new FixtureOrigins(),
    sessions,
    warningSink: (message) => warnings.push(message),
  });
}

const ENDED: SessionEndState = { state: "ended", status: "ended" };

describe("ended-session question sweep (spec/feature/operations.md §14)", () => {
  it("discards open questions whose sessions Concordia confirmed as ended and frees maxOpen", async () => {
    const db = database();
    seedCard(db, "C1", "claude-jsonl:lictor-ended/a.jsonl#card-sha256-1");
    const questionId = seedQuestion(db, [{ kind: "card", id: "C1" }], 1);
    const repository = new QuestionRepository(db);
    expect(repository.openCount()).toBe(1);
    expect(() => repository.createOpen({
      question: "q", context: "c", category: "review", domain: "work", visibility: "public",
      gapKind: "retrieval-miss", targets: [{ kind: "query_log", id: "L1" }],
    }, 1)).toThrow(QuestionCapacityError);

    const result = await sweeper(db, new FixtureSessions({ "lictor-ended": ENDED })).sweep();

    expect(result).toEqual({ discarded: 1, unconfirmed: 0 });
    const queue = new QuestionQueueRepository(db);
    expect(queue.get(questionId)).toMatchObject({
      status: "discarded",
      discardReason: "ended-session",
    });
    expect(queue.get(questionId)?.discardedAt).toEqual(expect.any(Number));
    // discarded は maxOpen に数えない。
    expect(repository.openCount()).toBe(0);
    expect(() => repository.createOpen({
      question: "q", context: "c", category: "review", domain: "work", visibility: "public",
      gapKind: "retrieval-miss", targets: [{ kind: "query_log", id: "L1" }],
    }, 1)).not.toThrow();
  });

  it("keeps the question when Concordia cannot be reached (unknown is never ended)", async () => {
    const db = database();
    seedCard(db, "C1", "claude-jsonl:lictor-unreachable/a.jsonl#card-sha256-1");
    const questionId = seedQuestion(db, [{ kind: "card", id: "C1" }]);
    const warnings: string[] = [];

    const result = await sweeper(db, new FixtureSessions({}), warnings).sweep();

    expect(result).toEqual({ discarded: 0, unconfirmed: 1 });
    expect(new QuestionQueueRepository(db).get(questionId)?.status).toBe("open");
    expect(warnings.join("\n")).toContain("Concordia unreachable");
  });

  it("keeps the question while any evidence card has a live or unidentifiable origin", async () => {
    const db = database();
    seedCard(db, "C1", "claude-jsonl:lictor-ended/a.jsonl#card-sha256-1");
    seedCard(db, "C2", "claude-jsonl:lictor-live/b.jsonl#card-sha256-2");
    seedCard(db, "C3", "memory:notes.md#card-sha256-3");
    const pair = seedQuestion(db, [{ kind: "card-pair", id: "C1:C2" }]);
    const memory = seedQuestion(db, [{ kind: "card", id: "C3" }]);
    const queryOnly = seedQuestion(db, [{ kind: "query_log", id: "L1" }]);

    await sweeper(db, new FixtureSessions({
      "lictor-ended": ENDED,
      "lictor-live": { state: "live", status: "active" },
    })).sweep();

    const queue = new QuestionQueueRepository(db);
    expect([pair, memory, queryOnly].map((id) => queue.get(id)?.status)).toEqual([
      "open", "open", "open",
    ]);
  });

  it("does not discard a question that already has a saved human answer", async () => {
    const db = database();
    seedCard(db, "C1", "claude-jsonl:lictor-ended/a.jsonl#card-sha256-1");
    const questionId = seedQuestion(db, [{ kind: "card", id: "C1" }]);
    const queue = new QuestionQueueRepository(db);
    queue.recordAnswer({ questionId, text: "A にする", answeredVia: "ui" });

    await sweeper(db, new FixtureSessions({ "lictor-ended": ENDED })).sweep();

    expect(queue.get(questionId)?.status).toBe("open");
  });

  it("asks Concordia once per session within a sweep", async () => {
    const db = database();
    seedCard(db, "C1", "claude-jsonl:lictor-ended/a.jsonl#card-sha256-1");
    seedCard(db, "C2", "claude-jsonl:lictor-ended/a.jsonl#card-sha256-2");
    seedQuestion(db, [{ kind: "card", id: "C1" }]);
    seedQuestion(db, [{ kind: "card", id: "C2" }]);
    const sessions = new FixtureSessions({ "lictor-ended": ENDED });

    await sweeper(db, sessions).sweep();

    expect(sessions.lookups).toEqual(["lictor-ended"]);
  });
});

describe("late answers to discarded questions", () => {
  async function discardedQuestion(db: GeniusDatabase): Promise<string> {
    seedCard(db, "C1", "claude-jsonl:lictor-ended/a.jsonl#card-sha256-1");
    const questionId = seedQuestion(db, [{ kind: "card", id: "C1" }]);
    await sweeper(db, new FixtureSessions({ "lictor-ended": ENDED })).sweep();
    return questionId;
  }

  it("rejects a UI answer, logs why, and stores nothing", async () => {
    const db = database();
    const questionId = await discardedQuestion(db);
    const queue = new QuestionQueueRepository(db);
    const warnings: string[] = [];
    const answers = new QuestionAnswerService({
      cards: {} as ApiServices["cards"],
      llm: {} as DistillLlm,
      queue,
      warningSink: (message) => warnings.push(message),
    });

    const attempt = answers.answer({ questionId, text: "B にする", answeredVia: "ui" });
    await expect(attempt).rejects.toBeInstanceOf(QuestionDiscardedError);
    await expect(answers.answer({ questionId, text: "B", answeredVia: "ui" }))
      .rejects.toBeInstanceOf(QuestionNotOpenError);
    expect(warnings.join("\n")).toContain("question was discarded (ended-session)");
    expect(queue.get(questionId)?.answers).toEqual([]);
    expect(() => queue.recordAnswer({ questionId, text: "B", answeredVia: "ui" }))
      .toThrow(QuestionNotOpenError);
  });

  it("ignores a Discord reply to a discarded question and says so", async () => {
    const db = database();
    const questionId = await discardedQuestion(db);
    const queue = new QuestionQueueRepository(db);
    queue.markAsked(questionId, "MSG1", 1);
    // discarded は返信待ちに数えないので、返信を読みに行くのは他に open の配信済み
    // 質問があるときだけ。そのとき discarded 宛ての返信が混ざっても取り込まない。
    const stillOpen = seedQuestion(db, [{ kind: "query_log", id: "L1" }]);
    queue.markAsked(stillOpen, "MSG2", 1);
    const warnings: string[] = [];
    let answered = 0;
    const relay = new DiscordQuestionRelay({
      answers: { answer: async () => { answered += 1; return {} as never; } } as never,
      channel: {
        ask: async () => "unused",
        replies: async () => [{
          id: "R1",
          in_reply_to: "MSG1",
          text: "A",
          metadata: { discord_user_id: "neco" },
        }],
      } as never,
      maxPerRun: 5,
      deciderDiscordUserId: "neco",
      queue,
      warningSink: (message) => warnings.push(message),
    });

    await relay.run();

    expect(answered).toBe(0);
    expect(warnings.join("\n")).toContain(`ignored a late Discord answer to ${questionId}`);
  });

  it("lists discarded questions only when asked for explicitly", async () => {
    const db = database();
    const questionId = await discardedQuestion(db);
    const queue = new QuestionQueueRepository(db);
    expect(queue.list({ limit: 50, offset: 0 }).map((entry) => entry.id)).not.toContain(questionId);
    expect(queue.list({ status: "open", limit: 50, offset: 0 })).toEqual([]);
    expect(queue.list({ status: "discarded", limit: 50, offset: 0 }).map((entry) => entry.id))
      .toEqual([questionId]);
  });
});

describe("migration 013 for questions", () => {
  it("rebuilds questions with every row, target, and answer intact", () => {
    const db = openDatabase(":memory:");
    databases.push(db);
    runMigrations(db, MIGRATIONS.filter((migration) => migration.version <= 12));
    const questionId = seedQuestion(db, [{ kind: "card", id: "C9" }]);
    new QuestionQueueRepository(db).recordAnswer({ questionId, text: "a", answeredVia: "ui" });
    db.prepare("UPDATE questions SET status = 'dismissed' WHERE id = ?").run(questionId);

    expect(runMigrations(db)).toEqual([13]);

    const queue = new QuestionQueueRepository(db);
    expect(queue.get(questionId)).toMatchObject({
      status: "dismissed",
      discardedAt: null,
      discardReason: null,
      targets: [{ kind: "card", id: "C9" }],
    });
    expect(queue.get(questionId)?.answers).toHaveLength(1);
    expect(db.pragma("foreign_keys", { simple: true })).toBe(1);
    expect(db.pragma("foreign_key_check")).toEqual([]);
    // 状態と discard 列の対応は CHECK が守る。
    expect(() => db.prepare("UPDATE questions SET status = 'discarded' WHERE id = ?").run(questionId))
      .toThrow(/CHECK/);
    // 子表の外部キーは作り直し後も効いている。
    expect(() => db.prepare(
      "INSERT INTO question_targets(id, question_id, target_kind, target_id) VALUES ('T', 'missing', 'card', 'X')",
    ).run()).toThrow(/FOREIGN KEY/);
  });
});
