import { afterEach, beforeEach, describe, expect, it } from "vitest";
import { CardRepository } from "../../src/cards/card-repository.js";
import { CardDiscardedError } from "../../src/cards/card-discarded-error.js";
import { openDatabase, type GeniusDatabase } from "../../src/db/database.js";
import { runMigrations } from "../../src/db/migrate.js";
import type { CreateCardInput, DistilledCard } from "../../src/domain/card.js";
import type { PublicCardGate } from "../../src/distill/public-card-gate.js";
import { qualityRouteEligible } from "../../src/elegantia/quality-route-eligibility.js";
import type { EmbeddingClient } from "../../src/embedding/types.js";
import { VectorStore } from "../../src/embedding/vector-store.js";
import { evaluateRecallAtK } from "../../src/eval/recall.js";
import { CardFeedbackRepository } from "../../src/feedback/feedback-repository.js";
import { CardFeedbackService } from "../../src/feedback/feedback-service.js";
import { CardOutcomeRepository } from "../../src/outcome/outcome-repository.js";
import { CardOutcomeService } from "../../src/outcome/outcome-service.js";
import { QueryService } from "../../src/query/query-service.js";
import { GapRepository } from "../../src/questions/gap-repository.js";
import { CardService } from "../../src/services/card-service.js";
import { SqliteDistillationCardGateway } from "../../src/services/distillation-card-gateway.js";
import { SqliteQueryVectorPort } from "../../src/services/query-vector-port.js";
import { StatsRepository } from "../../src/stats/stats-repository.js";

const DIMENSION = 1024;
const UNIT = [1, ...new Array<number>(DIMENSION - 1).fill(0)];

const passThroughGate: PublicCardGate = { check: async (card) => card };

/** Every card embeds to the same point, so only the active filter decides what is returned. */
class FixedEmbedder implements EmbeddingClient {
  readonly model = "fixed";
  readonly dimension = DIMENSION;
  async assertReady(): Promise<void> {}
  async embed(texts: readonly string[]): Promise<number[][]> {
    return texts.map(() => [...UNIT]);
  }
}

function cardInput(overrides: Partial<CreateCardInput> = {}): CreateCardInput {
  return {
    domain: "work",
    visibility: "public",
    category: null,
    situation: "A session ended while asking which option to take",
    judgment: "Option A",
    rationale: "Proposed by the assistant, never confirmed by the human",
    tags: ["fixture"],
    confidence: 0.4,
    sourceRef: "claude-jsonl:proj/session.jsonl#card-sha256-1",
    sourceTier: 2,
    ...overrides,
  };
}

describe("discarded cards (spec/feature/operations.md §14)", () => {
  let database: GeniusDatabase;
  let cards: CardRepository;
  let service: CardService;
  let vectors: VectorStore;
  let queryPort: SqliteQueryVectorPort;
  let stats: StatsRepository;
  let gateway: SqliteDistillationCardGateway;
  const embedder = new FixedEmbedder();

  beforeEach(() => {
    database = openDatabase(":memory:");
    runMigrations(database);
    cards = new CardRepository(database);
    vectors = new VectorStore(database, DIMENSION);
    service = new CardService(database, cards, embedder, vectors, passThroughGate);
    queryPort = new SqliteQueryVectorPort(database, DIMENSION);
    stats = new StatsRepository(database);
    gateway = new SqliteDistillationCardGateway(database, embedder, service);
  });

  afterEach(() => database.close());

  it("stores the discard timestamp and reason together at creation", async () => {
    const card = await service.saveCheckedWithEmbedding(cardInput({ discardReason: "ended-session" }));
    expect(typeof card.discardedAt).toBe("number");
    expect(card.discardReason).toBe("ended-session");
    expect(cards.requireById(card.id)).toMatchObject({
      discardedAt: card.discardedAt,
      discardReason: "ended-session",
    });

    const active = await service.saveCheckedWithEmbedding(
      cardInput({ sourceRef: "memory:a.md#1" }),
    );
    expect(active.discardedAt).toBeNull();
    expect(active.discardReason).toBeNull();
  });

  it("never appears in list, count, vector search, query port, or public export", async () => {
    await service.saveCheckedWithEmbedding(cardInput({ discardReason: "ended-session" }));

    expect(cards.list()).toEqual([]);
    expect(cards.count()).toBe(0);
    expect(vectors.search(UNIT, 5)).toEqual([]);
    expect(queryPort.search(UNIT, { limit: 5 })).toEqual([]);
    await expect(stats.exportPublic()).resolves.toEqual([]);
  });

  it("is listed only when includeDiscarded is requested", async () => {
    const active = await service.saveCheckedWithEmbedding(cardInput({ sourceRef: "memory:a.md#1" }));
    const discarded = await service.saveCheckedWithEmbedding(
      cardInput({ discardReason: "ended-session" }),
    );

    expect(cards.list().map((card) => card.id)).toEqual([active.id]);
    expect(cards.list({ includeDiscarded: true }).map((card) => card.id).sort()).toEqual(
      [active.id, discarded.id].sort(),
    );
    expect(cards.count({ includeDiscarded: true })).toBe(2);
    const snapshot = await stats.get();
    expect(snapshot).toMatchObject({ total: 2, active: 1, discarded: 1 });
  });

  it("is never matched as a distillation duplicate", async () => {
    const stored = await service.saveCheckedWithEmbedding(
      cardInput({ discardReason: "ended-session" }),
    );
    const candidate: DistilledCard = {
      domain: stored.domain,
      visibility: stored.visibility,
      category: null,
      situation: stored.situation,
      judgment: stored.judgment,
      rationale: stored.rationale,
      tags: stored.tags,
      confidence: stored.confidence,
    };
    await expect(gateway.findDuplicate(candidate, 0.9)).resolves.toBeNull();
  });

  it("does not count as a hit in recall evaluation", async () => {
    const stored = await service.saveCheckedWithEmbedding(
      cardInput({ discardReason: "ended-session" }),
    );
    const query = new QueryService({ embedder, vectors: queryPort, queryLog: null });
    const evaluation = await evaluateRecallAtK(
      [{ query: "which option", expectedSourceRefs: [stored.sourceRef] }],
      query,
      5,
    );
    expect(evaluation.hits).toBe(0);
  });

  it("stays discarded through a patch, which cannot clear it", async () => {
    const stored = await service.saveCheckedWithEmbedding(
      cardInput({ discardReason: "ended-session" }),
    );
    await service.patch(stored.id, { judgment: "Option B", retired: false }, "ui");
    expect(cards.requireById(stored.id).discardedAt).toBe(stored.discardedAt);
    expect(cards.list()).toEqual([]);
  });

  it("is not eligible for Elegantia and is not curation material", async () => {
    const stored = await service.saveCheckedWithEmbedding(
      cardInput({ discardReason: "ended-session" }),
    );
    expect(qualityRouteEligible(stored)).toBe(false);
    // A curation gap would otherwise pick a retired+revised card; discard keeps it out.
    await service.patch(stored.id, { retired: true }, "ui");
    const gaps = new GapRepository(database);
    expect(gaps.listCuration(10)).toEqual([]);
    expect(gaps.listLowConfidence(0.9, 10)).toEqual([]);
  });

  it("refuses feedback and outcomes so they never feed learning", async () => {
    const stored = await service.saveCheckedWithEmbedding(
      cardInput({ discardReason: "ended-session" }),
    );
    const feedback = new CardFeedbackService({
      database,
      cards,
      feedback: new CardFeedbackRepository(database),
    });
    expect(() => feedback.record(stored.id, { rating: "good" })).toThrow(CardDiscardedError);

    const outcomes = new CardOutcomeService(cards, new CardOutcomeRepository(database));
    expect(() =>
      outcomes.record(
        stored.id,
        { adoptedDecision: "a", actualResult: "r", verdict: "match", recordedBy: "neco" },
        "api",
      ),
    ).toThrow(CardDiscardedError);
  });
});

describe("migration 013", () => {
  it("rejects a discard timestamp without a reason at the schema level", () => {
    const database = openDatabase(":memory:");
    try {
      runMigrations(database);
      expect(() =>
        database
          .prepare(
            `INSERT INTO clone_cards(
               id, domain, visibility, category, situation, judgment, rationale, tags,
               source_ref, source_tier, confidence, discarded_at, created_at, updated_at
             ) VALUES ('x', 'work', 'public', NULL, 's', 'j', 'r', '[]', 'memory:x#1', 1, 0.5, 5, 1, 1)`,
          )
          .run(),
      ).toThrow(/CHECK/);
    } finally {
      database.close();
    }
  });
});
