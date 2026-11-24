import { mkdtemp, rm } from "node:fs/promises";
import { tmpdir } from "node:os";
import { join } from "node:path";
import { afterEach, beforeEach, describe, expect, it, vi } from "vitest";
import { createApp } from "../../src/api/app.js";
import type { ApiServices, QueryInput } from "../../src/api/contracts.js";
import { CardRepository } from "../../src/cards/card-repository.js";
import { CategoryRepository } from "../../src/categories/category-repository.js";
import { ingestRunViewSchema } from "../../src/client/ingest-run-contract.js";
import { openDatabase, type GeniusDatabase } from "../../src/db/database.js";
import { runMigrations } from "../../src/db/migrate.js";
import type { DistilledCard } from "../../src/domain/card.js";
import type { PublicCardGate } from "../../src/distill/public-card-gate.js";
import type { EmbeddingClient } from "../../src/embedding/types.js";
import { CardFeedbackRepository } from "../../src/feedback/feedback-repository.js";
import { CardFeedbackService } from "../../src/feedback/feedback-service.js";
import { CardOutcomeRepository } from "../../src/outcome/outcome-repository.js";
import { CardOutcomeService } from "../../src/outcome/outcome-service.js";
import { SeatProposalService } from "../../src/seats/seat-proposal-service.js";
import { SeatRepository } from "../../src/seats/seat-repository.js";
import { VectorStore } from "../../src/embedding/vector-store.js";
import type { IngestOptions, IngestRunRecord } from "../../src/ingest/ingest-contracts.js";
import { IngestValidationError } from "../../src/ingest/ingest-service.js";
import { QueryService } from "../../src/query/query-service.js";
import { CardService } from "../../src/services/card-service.js";
import { HealthService } from "../../src/services/health-service.js";
import { SqliteQueryVectorPort } from "../../src/services/query-vector-port.js";
import { StatsRepository } from "../../src/stats/stats-repository.js";

const DIMENSION = 1024;

class SyntheticEmbedder implements EmbeddingClient {
  readonly model = "synthetic-local";
  readonly dimension = DIMENSION;
  calls = 0;
  invocations = 0;

  async assertReady(): Promise<void> {}

  async embed(texts: readonly string[]): Promise<number[][]> {
    this.calls += texts.length;
    this.invocations += 1;
    return texts.map((text) => vectorFor(text));
  }
}

class KeywordPublicCardGate implements PublicCardGate {
  readonly checked: DistilledCard[] = [];

  async check(card: DistilledCard): Promise<DistilledCard> {
    if (card.visibility === "sensitive") return card;
    this.checked.push(card);
    return JSON.stringify(card).includes("private-marker")
      ? { ...card, visibility: "sensitive" }
      : card;
  }
}

describe("clone API", () => {
  let directory: string;
  let database: GeniusDatabase;
  let embedder: SyntheticEmbedder;
  let cards: CardService;
  let publicCardGate: KeywordPublicCardGate;
  let services: ApiServices;
  let ingestOptions: IngestOptions | null;
  let ingestRun: IngestRunRecord;

  beforeEach(async () => {
    directory = await mkdtemp(join(tmpdir(), "genius-api-"));
    database = openDatabase(join(directory, "genius.db"));
    runMigrations(database);
    embedder = new SyntheticEmbedder();
    publicCardGate = new KeywordPublicCardGate();
    const repository = new CardRepository(database);
    const vectors = new VectorStore(database, DIMENSION);
    cards = new CardService(database, repository, embedder, vectors, publicCardGate);
    const query = new QueryService({
      embedder,
      vectors: new SqliteQueryVectorPort(database, DIMENSION),
    });
    const stats = new StatsRepository(database);
    ingestOptions = null;
    ingestRun = {
      id: "01RUN",
      sources: ["memory"],
      status: "running",
      filesProcessed: 0,
      cardsCreated: 0,
      cardsMerged: 0,
      skipped: 0,
      failedDocuments: 0,
      elegantia: null,
      startedAt: 1,
      finishedAt: null,
      error: null,
    };
    services = {
      health: new HealthService(cards, embedder, false),
      query,
      cards,
      categories: new CategoryRepository(database),
      ingest: {
        start: (options) => {
          ingestOptions = options;
          return ingestRun;
        },
        status: (id) => (id === ingestRun.id ? ingestRun : null),
        unresolvedFailures: () => 0,
      },
      stats,
      feedback: new CardFeedbackService({
        database,
        cards: repository,
        feedback: new CardFeedbackRepository(database),
      }),
      outcome: new CardOutcomeService(repository, new CardOutcomeRepository(database)),
      seats: new SeatProposalService({
        seats: new SeatRepository(database),
        cards: repository,
        classifier: {
          async noul() { throw new Error("noul is not used by seat proposals"); },
          async choice() { return { label: "architecture", confidence: 0.8 }; },
        },
      }),
      // Queue behaviour has its own suite (question-api.test.ts); this one only
      // needs the shape so createApp can register the routes.
      questions: {
        async list() { return []; },
        async get() { return null; },
        async answer() { throw new Error("answer is covered by question-api.test.ts"); },
        async dismiss() { throw new Error("dismiss is covered by question-api.test.ts"); },
      },
    };
  });

  afterEach(async () => {
    database.close();
    await rm(directory, { recursive: true, force: true });
  });

  it("answers healthz from the front worker alone, without reading cards", async () => {
    // 依存 (カード表 / 埋め込み) を触らないことが要点。触ると遅さが生存判定へ漏れる
    // (spec/feature/operations.md §9)。カード数を数えていないので 0 枚でも 200。
    const countCards = vi.spyOn(cards, "count");
    const checkEmbedding = vi.spyOn(embedder, "assertReady");
    const response = await createApp(services).request("/healthz");

    expect(response.status).toBe(200);
    await expect(response.json()).resolves.toEqual({ ok: true });
    expect(countCards).not.toHaveBeenCalled();
    expect(checkEmbedding).not.toHaveBeenCalled();
  });

  it("reports model readiness and card count from readyz", async () => {
    await createCard("work", "public", "alpha", "fixture:alpha");
    const response = await createApp(services).request("/readyz");

    expect(response.status).toBe(200);
    await expect(response.json()).resolves.toEqual({
      ok: true,
      model: "synthetic-local",
      cards: 1,
      ollama: true,
      buildStale: false,
    });
  });

  it("reports a stale startup build from readyz", async () => {
    services.health = new HealthService(cards, embedder, true);

    const response = await createApp(services).request("/readyz");

    expect(response.status).toBe(200);
    await expect(response.json()).resolves.toMatchObject({
      ok: true,
      buildStale: true,
    });
  });

  it("returns 503 from readyz when the embedding backend is unavailable", async () => {
    vi.spyOn(embedder, "assertReady").mockRejectedValueOnce(new Error("backend unavailable"));
    const response = await createApp(services).request("/readyz");

    expect(response.status).toBe(503);
    await expect(response.json()).resolves.toEqual({
      ok: false,
      model: "synthetic-local",
      cards: 0,
      ollama: false,
      buildStale: false,
    });
  });

  it("queries by quadrant, excludes superseded cards, and obeys k", async () => {
    const alpha = await createCard("work", "public", "alpha", "fixture:alpha");
    await createCard("work", "sensitive", "alpha private", "fixture:private");
    await createCard("hobby", "public", "alpha hobby", "fixture:hobby");
    const old = await createCard("work", "public", "alpha old", "fixture:old");
    cards.markSuperseded(old.id, alpha.id);
    const app = createApp(services);

    const response = await app.request("/api/clone/query", {
      method: "POST",
      headers: { "content-type": "application/json" },
      body: JSON.stringify({ text: "alpha", domain: "work", visibility: "public", k: 1 }),
    });
    const body = (await response.json()) as { cards: Array<{ id: string }>; tookMs: number };

    expect(response.status).toBe(200);
    expect(body.cards).toHaveLength(1);
    expect(body.cards[0]?.id).toBe(alpha.id);
    expect(body.cards.some((card) => card.id === old.id)).toBe(false);
    expect(body.tookMs).toBeGreaterThanOrEqual(0);
  });

  it("batches several queries into a single embedding round trip", async () => {
    const alpha = await createCard("work", "public", "alpha", "fixture:alpha");
    const beta = await createCard("hobby", "public", "beta", "fixture:beta");
    const app = createApp(services);
    const invocationsBefore = embedder.invocations;

    const response = await app.request("/api/clone/query-batch", {
      method: "POST",
      headers: { "content-type": "application/json" },
      body: JSON.stringify({
        queries: [
          { text: "alpha", domain: "work", k: 1 },
          { text: "beta", domain: "hobby", k: 1 },
        ],
      }),
    });
    const body = (await response.json()) as {
      results: Array<{ cards: Array<{ id: string }>; tookMs: number }>;
    };

    expect(response.status).toBe(200);
    // One Ollama round trip for both queries, not two.
    expect(embedder.invocations).toBe(invocationsBefore + 1);
    expect(body.results).toHaveLength(2);
    expect(body.results[0]?.cards[0]?.id).toBe(alpha.id);
    expect(body.results[1]?.cards[0]?.id).toBe(beta.id);
  });

  it("rejects an empty or oversized query-batch request", async () => {
    const app = createApp(services);

    const empty = await app.request("/api/clone/query-batch", {
      method: "POST",
      headers: { "content-type": "application/json" },
      body: JSON.stringify({ queries: [] }),
    });
    expect(empty.status).toBe(400);

    const tooMany = await app.request("/api/clone/query-batch", {
      method: "POST",
      headers: { "content-type": "application/json" },
      body: JSON.stringify({
        queries: Array.from({ length: 51 }, () => ({ text: "alpha" })),
      }),
    });
    expect(tooMany.status).toBe(400);
  });

  it("supports card create, list, get, and patch without exposing DELETE", async () => {
    const app = createApp(services);
    const createdResponse = await app.request("/api/clone/cards", {
      method: "POST",
      headers: { "content-type": "application/json" },
      body: JSON.stringify(cardInput("work", "public", "alpha")),
    });
    const created = (await createdResponse.json()) as { id: string };
    const callsAfterCreate = embedder.calls;

    const patchResponse = await app.request(`/api/clone/cards/${created.id}`, {
      method: "PATCH",
      headers: { "content-type": "application/json" },
      body: JSON.stringify({ domain: "hobby" }),
    });
    const patched = (await patchResponse.json()) as { domain: string };
    const getResponse = await app.request(`/api/clone/cards/${created.id}`);
    const fetched = (await getResponse.json()) as { id: string; domain: string };
    const listResponse = await app.request(
      "/api/clone/cards?domain=hobby&tag=alpha&q=alpha&limit=10&offset=0",
    );
    const listed = (await listResponse.json()) as { cards: Array<{ id: string }> };

    expect(createdResponse.status).toBe(201);
    expect(patchResponse.status).toBe(200);
    expect(patched.domain).toBe("hobby");
    expect(embedder.calls).toBe(callsAfterCreate + 1);
    expect(getResponse.status).toBe(200);
    expect(fetched).toMatchObject({ id: created.id, domain: "hobby" });
    expect(listResponse.status).toBe(200);
    expect(listed.cards.map((card) => card.id)).toEqual([created.id]);
    expect((await app.request("/api/clone/cards/does-not-exist")).status).toBe(404);
    expect((await app.request(`/api/clone/cards/${created.id}`, { method: "DELETE" })).status).toBe(404);
  });

  it("starts an ingest run and exposes known and unknown run status", async () => {
    const app = createApp(services);
    const startResponse = await app.request("/api/clone/ingest/run", {
      method: "POST",
      headers: { "content-type": "application/json" },
      body: JSON.stringify({
        sources: ["claude-jsonl"],
        tier2: true,
        budgetFiles: 7,
        allowMissing: true,
      }),
    });
    const started = (await startResponse.json()) as { id: string; status: string };
    const statusResponse = await app.request(`/api/clone/ingest/runs/${ingestRun.id}`);
    const status = (await statusResponse.json()) as IngestRunRecord;

    expect(startResponse.status).toBe(202);
    expect(started).toEqual({ id: ingestRun.id, status: "running" });
    expect(ingestOptions).toEqual({
      sources: ["claude-jsonl"],
      tier2: true,
      budgetFiles: 7,
      allowMissing: true,
      retryFailed: false,
    });
    expect(statusResponse.status).toBe(200);
    expect(status).toEqual({ ...ingestRun, unresolvedFailures: 0 });
    // 消費側 (GeniusHttpClient.getIngestRun / Timer Delegation polling) の契約と
    // route 応答が乖離しないことを固定する (spec/feature/operations.md §4)。
    expect(ingestRunViewSchema.safeParse(status).success).toBe(true);
    expect((await app.request("/api/clone/ingest/runs/unknown")).status).toBe(404);
  });

  it("accepts tier2 without budgetFiles and forwards it as an unbounded run", async () => {
    // spec/feature/operations.md section 6: a missing budget means "process the
    // whole unread backlog", so the API must not require or inject a cap.
    const app = createApp(services);
    const response = await app.request("/api/clone/ingest/run", {
      method: "POST",
      headers: { "content-type": "application/json" },
      body: JSON.stringify({ sources: ["claude-jsonl", "codex-jsonl"], tier2: true }),
    });

    expect(response.status).toBe(202);
    expect(ingestOptions).toEqual({
      sources: ["claude-jsonl", "codex-jsonl"],
      tier2: true,
      allowMissing: false,
      retryFailed: false,
    });
  });

  it("reports stats and exports active public cards without source references", async () => {
    const alpha = await createCard("work", "public", "alpha", "private:absolute-looking-ref");
    await createCard("hobby", "sensitive", "beta", "fixture:sensitive", 2);
    const old = await createCard("work", "public", "old", "fixture:old");
    cards.markSuperseded(old.id, alpha.id);
    database
      .prepare(
        `INSERT INTO distill_runs(
           id, source, files_processed, cards_created, cards_merged, skipped,
           started_at, finished_at, notes
         ) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?)`,
      )
      .run("01STATS", "memory", 1, 1, 0, 0, 10, 42, '{"status":"completed","error":null}');
    const app = createApp(services);

    const statsResponse = await app.request("/api/clone/stats");
    const stats = (await statsResponse.json()) as {
      total: number;
      quadrants: Record<string, number>;
      tiers: Record<string, number>;
      lastIngestAt: number | null;
      superseded: number;
      retired: number;
      active: number;
      unresolvedIngestFailures: number;
    };
    const rejectedExport = await app.request("/api/clone/export");
    const exportResponse = await app.request("/api/clone/export?visibility=public");
    const exported = (await exportResponse.json()) as { cards: Array<Record<string, unknown>> };

    expect(stats.total).toBe(3);
    expect(stats.quadrants["work:public"]).toBe(2);
    expect(stats.quadrants["hobby:sensitive"]).toBe(1);
    expect(stats.tiers).toEqual({ "1": 2, "2": 1 });
    expect(stats.lastIngestAt).toBe(42);
    expect(stats.superseded).toBe(1);
    expect(stats.retired).toBe(0);
    expect(stats.active).toBe(2);
    expect(stats.unresolvedIngestFailures).toBe(0);
    expect(rejectedExport.status).toBe(400);
    expect(exported.cards).toHaveLength(1);
    expect(exported.cards[0]?.id).toBe(alpha.id);
    expect(exported.cards[0]).not.toHaveProperty("sourceRef");
    expect(exported.cards[0]?.visibility).toBe("public");
  });

  it("checks manual public writes and downgrades flagged create or patch content", async () => {
    const app = createApp(services);
    const flaggedCreate = await app.request("/api/clone/cards", {
      method: "POST",
      headers: { "content-type": "application/json" },
      body: JSON.stringify(cardInput("work", "public", "private-marker")),
    });
    const flaggedCreated = (await flaggedCreate.json()) as { visibility: string };

    const sensitive = await createCard("work", "sensitive", "transition", "fixture:transition");
    const promotedResponse = await app.request(`/api/clone/cards/${sensitive.id}`, {
      method: "PATCH",
      headers: { "content-type": "application/json" },
      body: JSON.stringify({ visibility: "public" }),
    });
    const promoted = (await promotedResponse.json()) as { visibility: string };

    const safe = await createCard("work", "public", "safe", "fixture:safe");
    const flaggedPatchResponse = await app.request(`/api/clone/cards/${safe.id}`, {
      method: "PATCH",
      headers: { "content-type": "application/json" },
      body: JSON.stringify({ rationale: "private-marker rationale" }),
    });
    const flaggedPatch = (await flaggedPatchResponse.json()) as { visibility: string };

    expect(flaggedCreate.status).toBe(201);
    expect(flaggedCreated.visibility).toBe("sensitive");
    expect(promotedResponse.status).toBe(200);
    expect(promoted.visibility).toBe("public");
    expect(flaggedPatchResponse.status).toBe(200);
    expect(flaggedPatch.visibility).toBe("sensitive");
    expect(publicCardGate.checked).toHaveLength(4);
  });

  it("returns 400 for malformed, unknown, and semantically invalid request input", async () => {
    const app = createApp(services);
    const malformedResponses = await Promise.all(
      ["/api/clone/query", "/api/clone/cards", "/api/clone/ingest/run"].map((path) =>
        app.request(path, {
          method: "POST",
          headers: { "content-type": "application/json" },
          body: "{",
        }),
      ),
    );
    const misspelledVisibility = await app.request("/api/clone/query", {
      method: "POST",
      headers: { "content-type": "application/json" },
      body: JSON.stringify({ text: "decision", visiblity: "public" }),
    });
    const implicitTierTwo = await app.request("/api/clone/ingest/run", {
      method: "POST",
      headers: { "content-type": "application/json" },
      body: JSON.stringify({ sources: ["claude-jsonl"] }),
    });
    // The budget is only a Tier 2 cap, so a Tier 1-only request that supplies
    // one must fail loudly. This is the branch of the schema's superRefine kept
    // when the "budgetFiles is required for tier2" branch was dropped
    // (spec/feature/operations.md section 6); without it, making the budget
    // optional would turn a caller-supplied cap into a silent no-op.
    const budgetWithoutTierTwo = await app.request("/api/clone/ingest/run", {
      method: "POST",
      headers: { "content-type": "application/json" },
      body: JSON.stringify({ sources: ["memory"], budgetFiles: 5 }),
    });
    services.ingest.start = () => {
      throw new IngestValidationError("Ingest source is not configured: memory");
    };
    const unconfiguredSource = await app.request("/api/clone/ingest/run", {
      method: "POST",
      headers: { "content-type": "application/json" },
      body: JSON.stringify({ sources: ["memory"] }),
    });

    expect(malformedResponses.map((response) => response.status)).toEqual([400, 400, 400]);
    expect(misspelledVisibility.status).toBe(400);
    expect(implicitTierTwo.status).toBe(400);
    expect(budgetWithoutTierTwo.status).toBe(400);
    expect(unconfiguredSource.status).toBe(400);
    expect(ingestOptions).toBeNull();
  });

  it("filters queries by controlled-vocabulary categories and rejects unknown values", async () => {
    const filed = await createCard("work", "public", "alpha filed", "fixture:filed", 1, "impl-design");
    await createCard("work", "public", "alpha other", "fixture:other", 1, "writing");
    await createCard("work", "public", "alpha blank", "fixture:blank");
    const app = createApp(services);

    const filtered = await app.request("/api/clone/query", {
      method: "POST",
      headers: { "content-type": "application/json" },
      body: JSON.stringify({ text: "alpha", categories: ["impl-design", "review"], k: 10 }),
    });
    const filteredBody = (await filtered.json()) as { cards: Array<{ id: string }> };
    const unknown = await app.request("/api/clone/query", {
      method: "POST",
      headers: { "content-type": "application/json" },
      body: JSON.stringify({ text: "alpha", categories: ["not-a-category"] }),
    });
    const unknownBatch = await app.request("/api/clone/query-batch", {
      method: "POST",
      headers: { "content-type": "application/json" },
      body: JSON.stringify({ queries: [{ text: "alpha", categories: ["not-a-category"] }] }),
    });
    const emptyCategories = await app.request("/api/clone/query", {
      method: "POST",
      headers: { "content-type": "application/json" },
      body: JSON.stringify({ text: "alpha", categories: [] }),
    });

    expect(filtered.status).toBe(200);
    expect(filteredBody.cards.map((card) => card.id)).toEqual([filed.id]);
    expect(unknown.status).toBe(400);
    await expect(unknown.json()).resolves.toEqual({ error: "Unknown categories: not-a-category" });
    expect(unknownBatch.status).toBe(400);
    expect(emptyCategories.status).toBe(400);
  });

  it("filters card list and public export by category", async () => {
    const filed = await createCard("work", "public", "alpha filed", "fixture:filed", 1, "impl-design");
    await createCard("work", "public", "alpha other", "fixture:other", 1, "writing");
    const app = createApp(services);

    const listResponse = await app.request("/api/clone/cards?category=impl-design");
    const listed = (await listResponse.json()) as { cards: Array<{ id: string }> };
    const unknownList = await app.request("/api/clone/cards?category=not-a-category");
    const exportResponse = await app.request("/api/clone/export?visibility=public&category=impl-design");
    const exported = (await exportResponse.json()) as { cards: Array<{ id: string; category: string }> };
    const unknownExport = await app.request("/api/clone/export?visibility=public&category=not-a-category");

    expect(listResponse.status).toBe(200);
    expect(listed.cards.map((card) => card.id)).toEqual([filed.id]);
    expect(unknownList.status).toBe(400);
    expect(exportResponse.status).toBe(200);
    expect(exported.cards.map((card) => card.id)).toEqual([filed.id]);
    expect(exported.cards[0]?.category).toBe("impl-design");
    expect(unknownExport.status).toBe(400);
  });

  it("lists seeded categories and creates new ones without exposing DELETE", async () => {
    const app = createApp(services);

    const listResponse = await app.request("/api/clone/categories");
    const listed = (await listResponse.json()) as { categories: Array<{ name: string }> };
    const created = await app.request("/api/clone/categories", {
      method: "POST",
      headers: { "content-type": "application/json" },
      body: JSON.stringify({ name: "gamedev", description: "Game design judgments" }),
    });
    const duplicate = await app.request("/api/clone/categories", {
      method: "POST",
      headers: { "content-type": "application/json" },
      body: JSON.stringify({ name: "gamedev", description: "Duplicate" }),
    });
    const card = await createCard("work", "public", "alpha game", "fixture:game", 1, "gamedev");

    expect(listResponse.status).toBe(200);
    expect(listed.categories.map((category) => category.name)).toContain("general");
    expect(listed.categories.map((category) => category.name)).toContain("ops-lifecycle");
    expect(created.status).toBe(201);
    expect(duplicate.status).toBe(409);
    expect(card.category).toBe("gamedev");
    expect(
      (await app.request("/api/clone/categories", { method: "DELETE" })).status,
    ).toBe(404);
  });

  it("rejects a sensitive-to-public promotion the gate still flags with 409", async () => {
    const flagged = await createCard(
      "work",
      "sensitive",
      "private-marker content",
      "fixture:flagged-promotion",
    );
    const app = createApp(services);

    const rejected = await app.request(`/api/clone/cards/${flagged.id}`, {
      method: "PATCH",
      headers: { "content-type": "application/json" },
      body: JSON.stringify({ visibility: "public" }),
    });
    const body = (await rejected.json()) as { error: string };
    const unchanged = await (await app.request(`/api/clone/cards/${flagged.id}`)).json() as {
      visibility: string;
    };

    expect(rejected.status).toBe(409);
    expect(body.error).toContain("cannot be promoted to public");
    expect(unchanged.visibility).toBe("sensitive");
    expect(database.prepare("SELECT count(*) AS count FROM clone_card_revisions").get()).toEqual({
      count: 0,
    });
  });

  it("records quadrant and category patches in clone_card_revisions without content", async () => {
    const card = await createCard("work", "sensitive", "audited", "fixture:audited");
    const app = createApp(services);

    const domainPatch = await app.request(`/api/clone/cards/${card.id}`, {
      method: "PATCH",
      headers: { "content-type": "application/json" },
      body: JSON.stringify({ domain: "hobby", changedBy: "cli" }),
    });
    const categoryPatch = await app.request(`/api/clone/cards/${card.id}`, {
      method: "PATCH",
      headers: { "content-type": "application/json" },
      body: JSON.stringify({ category: "workflow" }),
    });
    const textOnlyPatch = await app.request(`/api/clone/cards/${card.id}`, {
      method: "PATCH",
      headers: { "content-type": "application/json" },
      body: JSON.stringify({ rationale: "updated rationale" }),
    });
    const unknownCategoryPatch = await app.request(`/api/clone/cards/${card.id}`, {
      method: "PATCH",
      headers: { "content-type": "application/json" },
      body: JSON.stringify({ category: "not-a-category" }),
    });
    const revisions = database
      .prepare<[string], { changed_fields: string; changed_by: string }>(
        "SELECT changed_fields, changed_by FROM clone_card_revisions WHERE card_id = ? ORDER BY id ASC",
      )
      .all(card.id);

    expect(domainPatch.status).toBe(200);
    expect(categoryPatch.status).toBe(200);
    expect(textOnlyPatch.status).toBe(200);
    expect(unknownCategoryPatch.status).toBe(400);
    expect(revisions).toEqual([
      { changed_fields: '["domain"]', changed_by: "cli" },
      { changed_fields: '["category"]', changed_by: "api" },
    ]);
    for (const revision of revisions) {
      expect(revision.changed_fields).not.toContain("audited");
    }
    // The decoded read path is the only way the trail is inspectable, so it is
    // asserted alongside the raw rows (spec/feature/operations.md Section 2).
    expect(
      cards.listRevisions(card.id).map((revision) => ({
        changedFields: revision.changedFields,
        changedBy: revision.changedBy,
      })),
    ).toEqual([
      { changedFields: ["domain"], changedBy: "cli" },
      { changedFields: ["category"], changedBy: "api" },
    ]);
  });

  it("sorts the card list by created time or confidence in both directions", async () => {
    const first = await createCard("work", "public", "alpha first", "fixture:first");
    const second = await createCard("work", "public", "alpha second", "fixture:second");
    const third = await createCard("work", "public", "alpha third", "fixture:third");
    // Confidence order differs from creation order so the two sorts cannot be
    // satisfied by the same sequence.
    await cards.patch(first.id, { confidence: 0.5 }, "cli");
    await cards.patch(second.id, { confidence: 0.1 }, "cli");
    await cards.patch(third.id, { confidence: 0.9 }, "cli");
    // Cards created inside the same millisecond would tie on created_at and
    // fall back to the random ULID tail; pin distinct timestamps instead.
    setCreatedAt([first.id, second.id, third.id]);
    const app = createApp(services);

    const ids = async (queryString: string) => {
      const response = await app.request(`/api/clone/cards?${queryString}`);
      expect(response.status).toBe(200);
      const body = (await response.json()) as { cards: Array<{ id: string }> };
      return body.cards.map((card) => card.id);
    };

    await expect(ids("sort=createdAt&order=asc")).resolves.toEqual([
      first.id,
      second.id,
      third.id,
    ]);
    await expect(ids("sort=createdAt&order=desc")).resolves.toEqual([
      third.id,
      second.id,
      first.id,
    ]);
    await expect(ids("sort=confidence&order=desc")).resolves.toEqual([
      third.id,
      first.id,
      second.id,
    ]);
    await expect(ids("sort=confidence&order=asc")).resolves.toEqual([
      second.id,
      first.id,
      third.id,
    ]);
    // Default order is unchanged: newest first.
    await expect(ids("limit=10")).resolves.toEqual([third.id, second.id, first.id]);
    expect((await app.request("/api/clone/cards?sort=situation")).status).toBe(400);
    expect((await app.request("/api/clone/cards?order=sideways")).status).toBe(400);
  });

  it("invalidates a hot card list after another SQLite connection changes a card", async () => {
    const card = await createCard("work", "public", "cached", "fixture:cached-external");
    const app = createApp(services);
    const path = "/api/clone/cards";

    // 既定 hotThreshold=2。2 回目の読み出し結果を保存する。
    await app.request(path);
    await app.request(path);

    const external = openDatabase(join(directory, "genius.db"));
    try {
      external
        .prepare("UPDATE clone_cards SET retired_at = ?, updated_at = ? WHERE id = ?")
        .run(2_000, 2_000, card.id);
    } finally {
      external.close();
    }

    const refreshed = await app.request(path);
    const body = (await refreshed.json()) as { cards: Array<{ id: string }> };
    expect(body.cards.map((entry) => entry.id)).not.toContain(card.id);
  });

  it("hides superseded cards from the list unless includeSuperseded is requested", async () => {
    const replacement = await createCard("work", "public", "alpha new", "fixture:new");
    const retired = await createCard("work", "public", "alpha old", "fixture:retired");
    cards.markSuperseded(retired.id, replacement.id);
    const app = createApp(services);

    const hidden = (await (await app.request("/api/clone/cards")).json()) as {
      cards: Array<{ id: string }>;
    };
    const shownResponse = await app.request("/api/clone/cards?includeSuperseded=true");
    const shown = (await shownResponse.json()) as { cards: Array<{ id: string }> };
    const invalid = await app.request("/api/clone/cards?includeSuperseded=yes");

    expect(hidden.cards.map((card) => card.id)).toEqual([replacement.id]);
    expect(shownResponse.status).toBe(200);
    expect(shown.cards.map((card) => card.id).sort()).toEqual(
      [replacement.id, retired.id].sort(),
    );
    expect(invalid.status).toBe(400);
  });

  it("lists discarded cards only on includeDiscarded and refuses feedback on them", async () => {
    const kept = await createCard("work", "public", "alpha kept", "fixture:kept");
    const discarded = await cards.saveWithEmbedding({
      ...cardInput("work", "public", "alpha unanswered"),
      sourceRef: "claude-jsonl:p/s.jsonl#card-sha256-x",
      sourceTier: 2,
      discardReason: "ended-session",
    });
    const app = createApp(services);
    const listedIds = async (queryString: string) => {
      const response = await app.request(`/api/clone/cards?${queryString}`);
      expect(response.status).toBe(200);
      const body = (await response.json()) as { cards: Array<{ id: string }> };
      return body.cards.map((card) => card.id).sort();
    };

    await expect(listedIds("limit=10")).resolves.toEqual([kept.id]);
    await expect(listedIds("limit=10&includeDiscarded=true")).resolves.toEqual(
      [kept.id, discarded.id].sort(),
    );
    expect((await app.request("/api/clone/cards?includeDiscarded=yes")).status).toBe(400);
    const exported = (await (await app.request("/api/clone/export?visibility=public")).json()) as {
      cards: Array<{ id: string }>;
    };
    expect(exported.cards.map((card) => card.id)).toEqual([kept.id]);
    const detail = (await (await app.request(`/api/clone/cards/${discarded.id}`)).json()) as {
      discardReason: string | null;
    };
    expect(detail.discardReason).toBe("ended-session");
    const feedback = await app.request(`/api/clone/cards/${discarded.id}/feedback`, {
      method: "POST",
      headers: { "content-type": "application/json" },
      body: JSON.stringify({ rating: "good" }),
    });
    expect(feedback.status).toBe(409);
  });

  it("retires a card through PATCH and keeps it out of the list and public export", async () => {
    const kept = await createCard("work", "public", "alpha kept", "fixture:kept");
    const target = await createCard("work", "public", "alpha stale", "fixture:stale");
    const app = createApp(services);
    const patchRetired = async (retired: boolean) =>
      app.request(`/api/clone/cards/${target.id}`, {
        method: "PATCH",
        headers: { "content-type": "application/json" },
        body: JSON.stringify({ retired, changedBy: "ui" }),
      });
    const listedIds = async (queryString: string) => {
      const response = await app.request(`/api/clone/cards?${queryString}`);
      expect(response.status).toBe(200);
      const body = (await response.json()) as { cards: Array<{ id: string }> };
      return body.cards.map((card) => card.id).sort();
    };
    const exportedIds = async () => {
      const response = await app.request("/api/clone/export?visibility=public");
      const body = (await response.json()) as { cards: Array<{ id: string }> };
      return body.cards.map((card) => card.id).sort();
    };

    const retiredResponse = await patchRetired(true);
    const retired = (await retiredResponse.json()) as { retiredAt: number | null };

    expect(retiredResponse.status).toBe(200);
    expect(retired.retiredAt).toBeGreaterThan(0);
    await expect(listedIds("limit=10")).resolves.toEqual([kept.id]);
    await expect(listedIds("limit=10&includeRetired=true")).resolves.toEqual(
      [kept.id, target.id].sort(),
    );
    // The retired card is excluded from the public export even though it is public.
    await expect(exportedIds()).resolves.toEqual([kept.id]);
    expect((await app.request("/api/clone/cards?includeRetired=yes")).status).toBe(400);

    const detail = (await (
      await app.request(`/api/clone/cards/${target.id}`)
    ).json()) as { retiredAt: number | null };
    expect(detail.retiredAt).toBe(retired.retiredAt);

    const reactivatedResponse = await patchRetired(false);
    const reactivated = (await reactivatedResponse.json()) as { retiredAt: number | null };

    expect(reactivatedResponse.status).toBe(200);
    expect(reactivated.retiredAt).toBeNull();
    await expect(listedIds("limit=10")).resolves.toEqual([kept.id, target.id].sort());
    await expect(exportedIds()).resolves.toEqual([kept.id, target.id].sort());
  });

  it("keeps a retired card out of query results", async () => {
    const kept = await createCard("work", "public", "alpha kept", "fixture:query-kept");
    const retired = await createCard("work", "public", "alpha stale", "fixture:query-stale");
    const app = createApp(services);

    await app.request(`/api/clone/cards/${retired.id}`, {
      method: "PATCH",
      headers: { "content-type": "application/json" },
      body: JSON.stringify({ retired: true }),
    });
    const response = await app.request("/api/clone/query", {
      method: "POST",
      headers: { "content-type": "application/json" },
      body: JSON.stringify({ text: "alpha", k: 5 }),
    });
    const body = (await response.json()) as { cards: Array<{ id: string }> };

    expect(response.status).toBe(200);
    expect(body.cards.map((card) => card.id)).toEqual([kept.id]);
  });

  it("returns the supersede chain in both directions", async () => {
    const oldest = await createCard("work", "public", "alpha oldest", "fixture:oldest");
    const middle = await createCard("work", "public", "alpha middle", "fixture:middle");
    const newest = await createCard("work", "public", "alpha newest", "fixture:newest");
    const sibling = await createCard("work", "public", "alpha sibling", "fixture:sibling");
    cards.markSuperseded(oldest.id, middle.id);
    cards.markSuperseded(sibling.id, middle.id);
    cards.markSuperseded(middle.id, newest.id);
    const app = createApp(services);

    const response = await app.request(`/api/clone/cards/${middle.id}/supersede-chain`);
    const chain = (await response.json()) as {
      card: { id: string };
      supersedes: Array<{ id: string }>;
      supersededBy: Array<{ id: string }>;
    };
    const leafResponse = await app.request(`/api/clone/cards/${newest.id}/supersede-chain`);
    const leaf = (await leafResponse.json()) as {
      supersedes: Array<{ id: string }>;
      supersededBy: Array<{ id: string }>;
    };

    expect(response.status).toBe(200);
    expect(chain.card.id).toBe(middle.id);
    expect(chain.supersedes.map((card) => card.id).sort()).toEqual(
      [oldest.id, sibling.id].sort(),
    );
    expect(chain.supersededBy.map((card) => card.id)).toEqual([newest.id]);
    // The newest card transitively replaced all three retired cards.
    expect(leaf.supersedes.map((card) => card.id).sort()).toEqual(
      [middle.id, oldest.id, sibling.id].sort(),
    );
    expect(leaf.supersededBy).toEqual([]);
    expect((await app.request("/api/clone/cards/does-not-exist/supersede-chain")).status).toBe(404);
  });

  describe("card feedback", () => {
    async function postFeedback(cardId: string, body: unknown): Promise<Response> {
      return createApp(services).request(
        `/api/clone/cards/${encodeURIComponent(cardId)}/feedback`,
        {
          method: "POST",
          headers: { "content-type": "application/json" },
          body: JSON.stringify(body),
        },
      );
    }

    it("records a rating and returns the running summary", async () => {
      const card = await createCard("work", "public", "alpha", "fixture:feedback-1");

      const response = await postFeedback(card.id, { rating: "great", source: "test" });

      expect(response.status).toBe(201);
      const body = (await response.json()) as { summary: { great: number }; archived: boolean };
      expect(body.summary.great).toBe(1);
      expect(body.archived).toBe(false);

      const detail = (await (await createApp(services).request(
        `/api/clone/cards/${encodeURIComponent(card.id)}`,
      )).json()) as { feedback: { great: number } };
      expect(detail.feedback.great).toBe(1);

      const listed = (await (await createApp(services).request(
        "/api/clone/cards?includeRetired=true",
      )).json()) as { cards: Array<{ id: string; feedback: { great: number } }> };
      expect(listed.cards.find((listedCard) => listedCard.id === card.id)?.feedback.great).toBe(1);

      const history = (await (await createApp(services).request(
        `/api/clone/cards/${encodeURIComponent(card.id)}/feedback`,
      )).json()) as { archivedByFeedback: boolean };
      expect(history.archivedByFeedback).toBe(false);
    });

    it("rejects a rating outside the controlled vocabulary", async () => {
      const card = await createCard("work", "public", "alpha", "fixture:feedback-2");

      const response = await postFeedback(card.id, { rating: "terrible" });

      expect(response.status).toBe(400);
    });

    it("404s for an unknown card instead of recording an orphan rating", async () => {
      expect((await postFeedback("missing", { rating: "poor" })).status).toBe(404);
    });

    it("archives a card whose poor ratings pass the threshold and drops it from query", async () => {
      const card = await createCard("work", "public", "alpha", "fixture:feedback-3");
      await postFeedback(card.id, { rating: "poor" });
      await postFeedback(card.id, { rating: "poor" });
      const third = await postFeedback(card.id, { rating: "poor" });

      expect(((await third.json()) as { archived: boolean }).archived).toBe(true);

      const history = (await (await createApp(services).request(
        `/api/clone/cards/${encodeURIComponent(card.id)}/feedback`,
      )).json()) as { archivedByFeedback: boolean };
      expect(history.archivedByFeedback).toBe(true);

      const queried = await createApp(services).request("/api/clone/query", {
        method: "POST",
        headers: { "content-type": "application/json" },
        body: JSON.stringify({ text: "alpha", k: 8 }),
      });
      const cardsFound = ((await queried.json()) as { cards: { id: string }[] }).cards;
      expect(cardsFound.map((found) => found.id)).not.toContain(card.id);
    });

    it("refuses a public-only caller that sends a sensitive card id", async () => {
      const card = await createCard("work", "sensitive", "alpha", "fixture:feedback-4");

      const response = await postFeedback(card.id, { rating: "poor", publicOnly: true });

      expect(response.status).toBe(403);
    });

    it("keeps the free-text note out of the public export", async () => {
      const card = await createCard("work", "public", "alpha", "fixture:feedback-5");
      await postFeedback(card.id, { rating: "poor", note: "secret-note-marker" });

      const exported = await createApp(services).request("/api/clone/export");
      const listed = await createApp(services).request("/api/clone/cards");
      const detail = await createApp(services).request(
        `/api/clone/cards/${encodeURIComponent(card.id)}`,
      );

      expect(await exported.text()).not.toContain("secret-note-marker");
      expect(await listed.text()).not.toContain("secret-note-marker");
      expect(await detail.text()).not.toContain("secret-note-marker");
    });
  });

  /** Assigns strictly increasing created_at values in the given card order. */
  function setCreatedAt(ids: readonly string[]): void {
    const update = database.prepare("UPDATE clone_cards SET created_at = ? WHERE id = ?");
    ids.forEach((id, index) => {
      update.run(1_000 + index, id);
    });
  }

  describe("judgment outcome (spec/feature/judgment-outcome.md)", () => {
    async function putOutcome(cardId: string, body: unknown): Promise<Response> {
      return createApp(services).request(
        `/api/clone/cards/${encodeURIComponent(cardId)}/outcome`,
        {
          method: "PUT",
          headers: { "content-type": "application/json" },
          body: JSON.stringify(body),
        },
      );
    }

    const outcomeBody = {
      adoptedDecision: "Ship behind a flag",
      actualResult: "Rolled out without incidents",
      verdict: "match",
      recordedBy: "neco",
    };

    it("reads existing cards with a null outcome and seat", async () => {
      const card = await createCard("work", "public", "alpha", "fixture:outcome-1");
      const app = createApp(services);

      const detail = (await (await app.request(`/api/clone/cards/${card.id}`)).json()) as {
        outcome: unknown;
        seat: unknown;
      };
      const listed = (await (await app.request("/api/clone/cards")).json()) as {
        cards: Array<{ id: string; outcome: unknown; seat: unknown }>;
      };
      const single = await app.request(`/api/clone/cards/${card.id}/outcome`);

      expect(detail.outcome).toBeNull();
      expect(detail.seat).toBeNull();
      expect(listed.cards.find((entry) => entry.id === card.id)).toMatchObject({
        outcome: null,
        seat: null,
      });
      expect(single.status).toBe(200);
      expect(await single.json()).toEqual({ outcome: null });
    });

    it("stores an outcome via PUT and shows it on the card DTO", async () => {
      const card = await createCard("work", "public", "alpha", "fixture:outcome-2");

      const response = await putOutcome(card.id, outcomeBody);
      const stored = (await response.json()) as Record<string, unknown>;
      const detail = (await (await createApp(services).request(
        `/api/clone/cards/${card.id}`,
      )).json()) as { outcome: Record<string, unknown> };

      expect(response.status).toBe(200);
      expect(stored).toMatchObject({ ...outcomeBody, cardId: card.id, recordedVia: "api" });
      expect(typeof stored.recordedAt).toBe("number");
      expect(detail.outcome).toMatchObject({ verdict: "match", recordedBy: "neco" });

      const rewritten = await putOutcome(card.id, { ...outcomeBody, verdict: "mismatch", via: "ui" });
      expect(await rewritten.json()).toMatchObject({ verdict: "mismatch", recordedVia: "ui" });
    });

    it("rejects an unknown verdict, the discord path and unknown cards", async () => {
      const card = await createCard("work", "public", "alpha", "fixture:outcome-3");

      expect((await putOutcome(card.id, { ...outcomeBody, verdict: "maybe" })).status).toBe(400);
      expect((await putOutcome(card.id, { ...outcomeBody, via: "discord" })).status).toBe(400);
      expect((await putOutcome("missing", outcomeBody)).status).toBe(404);
      expect((await createApp(services).request("/api/clone/cards/missing/outcome")).status)
        .toBe(404);
    });

    it("returns per-seat match rates and validates the query", async () => {
      const seated = await createCard("work", "public", "alpha", "fixture:outcome-4");
      const other = await createCard("work", "public", "bravo", "fixture:outcome-5");
      const app = createApp(services);
      await services.seats.generate(10);
      services.seats.decide(seated.id, { action: "confirm", decidedBy: "neco" });
      await putOutcome(seated.id, outcomeBody);
      await putOutcome(other.id, { ...outcomeBody, verdict: "mismatch" });

      const all = (await (await app.request("/api/clone/stats/outcome")).json()) as {
        total: number;
        matchRate: number;
        bySeat: Array<{ seat: string | null; total: number }>;
      };
      const architecture = (await (await app.request(
        "/api/clone/stats/outcome?seat=architecture&from=0&to=2999-01-01",
      )).json()) as { total: number; matchRate: number };

      expect(all.total).toBe(2);
      expect(all.matchRate).toBe(0.5);
      expect(all.bySeat).toEqual([
        expect.objectContaining({ seat: "architecture", total: 1 }),
        expect.objectContaining({ seat: null, total: 1 }),
      ]);
      expect(architecture).toMatchObject({ total: 1, matchRate: 1 });
      expect((await app.request("/api/clone/stats/outcome?seat=ceo")).status).toBe(400);
      expect((await app.request("/api/clone/stats/outcome?from=5&to=1")).status).toBe(400);
    });
  });

  describe("judgment seats (spec/feature/judgment-outcome.md §4)", () => {
    async function post(path: string, body: unknown): Promise<Response> {
      return createApp(services).request(path, {
        method: "POST",
        headers: { "content-type": "application/json" },
        body: JSON.stringify(body),
      });
    }

    it("proposes seats and only a human decision tags the card", async () => {
      const card = await createCard("work", "public", "alpha", "fixture:seat-1");

      const generated = await post("/api/clone/seat-proposals/generate", { limit: 5 });
      const listed = (await (await createApp(services).request(
        "/api/clone/seat-proposals?status=proposed",
      )).json()) as { proposals: Array<{ cardId: string; proposedSeat: string }> };
      const before = (await (await createApp(services).request(
        `/api/clone/cards/${card.id}`,
      )).json()) as { seat: unknown };

      expect(await generated.json()).toMatchObject({ scanned: 1, proposed: 1, failed: 0 });
      expect(listed.proposals).toEqual([
        expect.objectContaining({ cardId: card.id, proposedSeat: "architecture" }),
      ]);
      expect(before.seat).toBeNull();

      const confirmed = await post(`/api/clone/seat-proposals/${card.id}/decision`, {
        action: "confirm",
        seat: "devops",
        decidedBy: "neco",
      });
      const after = (await (await createApp(services).request(
        `/api/clone/cards/${card.id}`,
      )).json()) as { seat: unknown };

      expect(confirmed.status).toBe(200);
      expect(await confirmed.json()).toMatchObject({ status: "confirmed", decidedSeat: "devops" });
      expect(after.seat).toBe("devops");

      const again = await post(`/api/clone/seat-proposals/${card.id}/decision`, {
        action: "reject",
        decidedBy: "neco",
      });
      expect(again.status).toBe(409);
    });

    it("rejects unknown seats and decisions without a proposal", async () => {
      const card = await createCard("work", "public", "alpha", "fixture:seat-2");

      expect((await post(`/api/clone/seat-proposals/${card.id}/decision`, {
        action: "confirm",
        seat: "ceo",
        decidedBy: "neco",
      })).status).toBe(400);
      expect((await post(`/api/clone/seat-proposals/${card.id}/decision`, {
        action: "confirm",
        decidedBy: "neco",
      })).status).toBe(409);
      expect((await post("/api/clone/seat-proposals/missing/decision", {
        action: "reject",
        decidedBy: "neco",
      })).status).toBe(404);
    });
  });

  async function createCard(
    domain: QueryInput["domain"] & string,
    visibility: QueryInput["visibility"] & string,
    text: string,
    sourceRef: string,
    sourceTier: 1 | 2 = 1,
    category?: string,
  ) {
    return cards.saveWithEmbedding({
      ...cardInput(domain, visibility, text),
      ...(category === undefined ? {} : { category }),
      sourceRef,
      sourceTier,
    });
  }
});

function cardInput(domain: "work" | "hobby", visibility: "public" | "sensitive", text: string) {
  return {
    domain,
    visibility,
    category: null as string | null,
    situation: `${text} situation`,
    judgment: `${text} judgment`,
    rationale: `${text} rationale`,
    tags: [text],
    confidence: 0.9,
  };
}

function vectorFor(text: string): number[] {
  const vector = new Array<number>(DIMENSION).fill(0);
  if (text.includes("alpha")) vector[0] = 1;
  else if (text.includes("beta")) vector[1] = 1;
  else vector[2] = 1;
  return vector;
}
