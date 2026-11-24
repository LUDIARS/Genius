import { ulid } from "ulid";
import {
  decisionAuthorSchema,
  distilledCardSchema,
  domainSchema,
  visibilitySchema,
  type CardPatch,
  type CloneCard,
  type CreateCardInput,
} from "../domain/card.js";
import { discardReasonSchema, type DiscardReason } from "../domain/discard.js";
import type { GeniusDatabase } from "../db/database.js";
import {
  notDiscardedCondition,
  notRetiredCondition,
  notSupersededCondition,
} from "./active-card-sql.js";
import {
  CLONE_CARD_COLUMNS,
  mapCloneCardRow,
  type CloneCardRow,
} from "./card-row.js";

export interface CardRepositoryOptions {
  idFactory?: () => string;
  clock?: () => number;
}

function dataVersion(database: GeniusDatabase): number {
  const version = database.pragma("data_version", { simple: true });
  if (typeof version !== "number" || !Number.isSafeInteger(version)) {
    throw new Error("SQLite PRAGMA data_version did not return a safe integer");
  }
  return version;
}

/** Sortable list columns, whitelisted so no caller value reaches the SQL text. */
const SORT_COLUMNS = {
  createdAt: "created_at",
  confidence: "confidence",
} as const;

export type CardSortField = keyof typeof SORT_COLUMNS;
export type CardSortOrder = "asc" | "desc";

export interface CardListFilters {
  domain?: "work" | "hobby";
  visibility?: "public" | "sensitive";
  category?: string;
  tag?: string;
  query?: string;
  limit?: number;
  offset?: number;
  includeSuperseded?: boolean;
  /** Retired cards are excluded unless this is set, mirroring includeSuperseded. */
  includeRetired?: boolean;
  /**
   * Discarded cards (spec/feature/operations.md §14) are excluded unless this
   * is set. They are only ever read on this explicit request.
   */
  includeDiscarded?: boolean;
  /** Default `createdAt` — the historical list order. */
  sort?: CardSortField;
  /** Default `desc` — newest / most confident first. */
  order?: CardSortOrder;
}

export interface CardCountOptions {
  includeSuperseded?: boolean;
  includeRetired?: boolean;
  includeDiscarded?: boolean;
}

function assertPaginationInteger(value: number, name: string, minimum: number): void {
  if (!Number.isSafeInteger(value) || value < minimum) {
    throw new Error(`${name} must be an integer >= ${minimum}`);
  }
}

/**
 * Builds the ORDER BY clause from the whitelisted sort field. `id` is appended
 * as a tiebreaker so paging stays stable when the sort column repeats.
 */
function buildOrderBy(sort: CardSortField, order: CardSortOrder): string {
  const column = SORT_COLUMNS[sort];
  if (column === undefined) throw new Error(`Unsupported card sort field: ${sort}`);
  if (order !== "asc" && order !== "desc") {
    throw new Error(`Unsupported card sort order: ${order}`);
  }
  const direction = order.toUpperCase();
  return `${column} ${direction}, id ${direction}`;
}

type NormalizedCreateInput = CreateCardInput & {
  decidedBy: string | null;
  discardReason: DiscardReason | null;
};

/** 戻りの `decidedBy` / `discardReason` は必ず確定させる (CloneCard 側は必須列)。 */
function normalizeCreateInput(input: CreateCardInput): NormalizedCreateInput {
  const card = distilledCardSchema.parse(input);
  const sourceRef = input.sourceRef.trim();
  if (sourceRef === "") throw new Error("sourceRef must not be empty");
  if (input.sourceTier !== 1 && input.sourceTier !== 2) {
    throw new Error("sourceTier must be 1 or 2");
  }
  // 未指定は「判断者不明」。 undefined のまま通すと CloneCard の必須列が欠ける。
  const decidedBy = input.decidedBy === null || input.decidedBy === undefined
    ? null
    : decisionAuthorSchema.parse(input.decidedBy);
  const discardReason = input.discardReason === null || input.discardReason === undefined
    ? null
    : discardReasonSchema.parse(input.discardReason);
  return { ...card, sourceRef, sourceTier: input.sourceTier, decidedBy, discardReason };
}

function assertCloneCard(card: CloneCard): CloneCard {
  const normalized = normalizeCreateInput(card);
  if (card.id.trim() === "") throw new Error("card id must not be empty");
  if (!Number.isSafeInteger(card.createdAt) || !Number.isSafeInteger(card.updatedAt)) {
    throw new Error("card timestamps must be epoch-millisecond integers");
  }
  if (card.supersededBy === card.id) {
    throw new Error("a card cannot supersede itself");
  }
  assertRetiredAt(card.retiredAt);
  assertDiscardPair(card.discardedAt, normalized.discardReason);
  return {
    ...normalized,
    id: card.id,
    supersededBy: card.supersededBy,
    retiredAt: card.retiredAt,
    discardedAt: card.discardedAt,
    createdAt: card.createdAt,
    updatedAt: card.updatedAt,
  };
}

/** `null` = active; anything else must be a usable epoch-millisecond value. */
function assertRetiredAt(retiredAt: number | null): void {
  if (retiredAt === null) return;
  if (!Number.isSafeInteger(retiredAt) || retiredAt <= 0) {
    throw new Error("card retiredAt must be a positive epoch-millisecond integer or null");
  }
}

/** Both discard columns are set together or not at all (migration 013 CHECK). */
function assertDiscardPair(discardedAt: number | null, reason: DiscardReason | null): void {
  if ((discardedAt === null) !== (reason === null)) {
    throw new Error("card discardedAt and discardReason must be set together");
  }
  if (discardedAt !== null && (!Number.isSafeInteger(discardedAt) || discardedAt <= 0)) {
    throw new Error("card discardedAt must be a positive epoch-millisecond integer or null");
  }
}

export class CardRepository {
  readonly #database: GeniusDatabase;
  readonly #idFactory: () => string;
  readonly #clock: () => number;
  /**
   * この repository からの書き込み回数。外部接続の変更は SQLite data_version と
   * 組み合わせて検知する (spec/feature/operations.md §10)。
   */
  #localWriteVersion = 0;

  public constructor(database: GeniusDatabase, options: CardRepositoryOptions = {}) {
    this.#database = database;
    this.#idFactory = options.idFactory ?? ulid;
    this.#clock = options.clock ?? Date.now;
  }

  /**
   * 現在の書き込み版。ローカル書き込みと別 SQLite 接続からの commit の両方を含む。
   *
   * @implements SPEC-GENIUS-CARD-GROUP-CACHE
   */
  public writeVersion(): string {
    return `${this.#localWriteVersion}:${dataVersion(this.#database)}`;
  }

  public prepareCreate(input: CreateCardInput): CloneCard {
    const normalized = normalizeCreateInput(input);
    const timestamp = this.#clock();
    return {
      ...normalized,
      id: this.#idFactory(),
      supersededBy: null,
      retiredAt: null,
      discardedAt: normalized.discardReason === null ? null : timestamp,
      createdAt: timestamp,
      updatedAt: timestamp,
    };
  }

  public create(input: CreateCardInput): CloneCard {
    const card = this.prepareCreate(input);
    this.insert(card);
    return card;
  }

  public insert(card: CloneCard): void {
    const normalized = assertCloneCard(card);
    this.#assertSupersedeChain(normalized.id, normalized.supersededBy);
    this.#database
      .prepare(
        `INSERT INTO clone_cards(
          id, domain, visibility, category, situation, judgment, rationale, tags,
          source_ref, source_tier, confidence, decided_by, superseded_by, retired_at,
          discarded_at, discard_reason, created_at, updated_at
        ) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)`,
      )
      .run(
        normalized.id,
        normalized.domain,
        normalized.visibility,
        normalized.category,
        normalized.situation,
        normalized.judgment,
        normalized.rationale,
        JSON.stringify(normalized.tags),
        normalized.sourceRef,
        normalized.sourceTier,
        normalized.confidence,
        normalized.decidedBy,
        normalized.supersededBy,
        normalized.retiredAt,
        normalized.discardedAt,
        normalized.discardReason,
        normalized.createdAt,
        normalized.updatedAt,
      );
    this.#localWriteVersion += 1;
  }

  /**
   * Updates a stored card. The discard columns are deliberately absent from the
   * UPDATE: discard is decided once, at insert, and nothing — a patch, a later
   * human answer, a merge — turns it back (spec/feature/operations.md §14).
   */
  public save(card: CloneCard): void {
    const normalized = assertCloneCard(card);
    this.#assertSupersedeChain(normalized.id, normalized.supersededBy);
    const result = this.#database
      .prepare(
        `UPDATE clone_cards SET
          domain = ?, visibility = ?, category = ?, situation = ?, judgment = ?,
          rationale = ?, tags = ?, source_ref = ?, source_tier = ?, confidence = ?,
          decided_by = ?, superseded_by = ?, retired_at = ?, created_at = ?, updated_at = ?
        WHERE id = ?`,
      )
      .run(
        normalized.domain,
        normalized.visibility,
        normalized.category,
        normalized.situation,
        normalized.judgment,
        normalized.rationale,
        JSON.stringify(normalized.tags),
        normalized.sourceRef,
        normalized.sourceTier,
        normalized.confidence,
        normalized.decidedBy,
        normalized.supersededBy,
        normalized.retiredAt,
        normalized.createdAt,
        normalized.updatedAt,
        normalized.id,
      );
    if (result.changes !== 1) throw new Error(`Card not found: ${normalized.id}`);
    this.#localWriteVersion += 1;
  }

  /**
   * 評価によるアーカイブ (spec/feature/card-feedback.md §4)。
   *
   * 既存の retire 機構をそのまま使い、由来だけ `retired_reason` に残す。
   * 既に retire 済みなら何もしない (人が落とした時刻を評価が上書きしない)。
   * 落とせたときだけ true。
   *
   * @implements SPEC-GENIUS-CARD-FEEDBACK-ARCHIVE
   */
  public archiveByFeedback(id: string): boolean {
    const now = this.#clock();
    const archived = this.#database
      .prepare(
        `UPDATE clone_cards
            SET retired_at = ?, retired_reason = 'feedback', updated_at = ?
          WHERE id = ? AND retired_at IS NULL`,
      )
      .run(now, now, id).changes === 1;
    // 落ちたときだけ版を進める。既に retire 済みで no-op だった場合まで進めると、
    // 何も変わっていないのにキャッシュを捨てることになる。
    if (archived) this.#localWriteVersion += 1;
    return archived;
  }

  /**
   * 再アーカイブ抑止の基準時刻 (§4)。これより新しい評価だけがアーカイブ判定に入る。
   * `null` = 一度も戻していないので全期間が対象。
   */
  public feedbackResetAt(id: string): number | null {
    const row = this.#database
      .prepare<[string], { feedback_reset_at: number | null }>(
        "SELECT feedback_reset_at FROM clone_cards WHERE id = ?",
      )
      .get(id);
    return row === undefined ? null : row.feedback_reset_at;
  }

  /** 評価による retire が現在も有効か。UI は手動 retire と区別して表示する。 */
  public isArchivedByFeedback(id: string): boolean {
    const row = this.#database
      .prepare<[string], { archived: 0 | 1 }>(
        `SELECT (retired_at IS NOT NULL AND retired_reason = 'feedback') AS archived
           FROM clone_cards WHERE id = ?`,
      )
      .get(id);
    return row?.archived === 1;
  }

  /**
   * 人が un-retire したときに呼ぶ。由来を消し、基準時刻を今にして、それ以前の
   * poor だけで即座に落とし直されないようにする。
   */
  public clearFeedbackArchive(id: string): void {
    const resetAt = this.#clock();
    this.#database
      .prepare(
        `UPDATE clone_cards
            SET retired_reason = NULL,
                feedback_reset_at = MAX(
                  ?,
                  COALESCE((SELECT MAX(created_at) FROM card_feedback WHERE card_id = ?), 0)
                )
          WHERE id = ?`,
      )
      .run(resetAt, id, id);
    this.#localWriteVersion += 1;
  }

  public getById(id: string): CloneCard | null {
    const row = this.#database
      .prepare<[string], CloneCardRow>(
        `SELECT ${CLONE_CARD_COLUMNS} FROM clone_cards WHERE id = ?`,
      )
      .get(id);
    return row === undefined ? null : mapCloneCardRow(row);
  }

  public requireById(id: string): CloneCard {
    const card = this.getById(id);
    if (card === null) throw new Error(`Card not found: ${id}`);
    return card;
  }

  public preparePatch(card: CloneCard, patch: CardPatch): CloneCard {
    const domain = patch.domain === undefined ? card.domain : domainSchema.parse(patch.domain);
    const visibility =
      patch.visibility === undefined
        ? card.visibility
        : visibilitySchema.parse(patch.visibility);
    const distilled = distilledCardSchema.parse({
      domain,
      visibility,
      category: patch.category === undefined ? card.category : patch.category,
      situation: patch.situation ?? card.situation,
      judgment: patch.judgment ?? card.judgment,
      rationale: patch.rationale ?? card.rationale,
      tags: patch.tags ?? card.tags,
      confidence: patch.confidence ?? card.confidence,
    });
    const supersededBy =
      patch.supersededBy === undefined ? card.supersededBy : patch.supersededBy;
    if (supersededBy === card.id) throw new Error("a card cannot supersede itself");
    this.#assertSupersedeChain(card.id, supersededBy);
    return {
      ...card,
      ...distilled,
      supersededBy,
      retiredAt: this.#nextRetiredAt(card, patch.retired),
      updatedAt: this.#clock(),
    };
  }

  public update(id: string, patch: CardPatch): CloneCard {
    const updated = this.preparePatch(this.requireById(id), patch);
    this.save(updated);
    return updated;
  }

  public list(filters: CardListFilters = {}): CloneCard[] {
    const limit = filters.limit ?? 100;
    const offset = filters.offset ?? 0;
    assertPaginationInteger(limit, "limit", 1);
    assertPaginationInteger(offset, "offset", 0);

    const clauses: string[] = [];
    const parameters: unknown[] = [];
    if (filters.domain !== undefined) {
      clauses.push("domain = ?");
      parameters.push(domainSchema.parse(filters.domain));
    }
    if (filters.visibility !== undefined) {
      clauses.push("visibility = ?");
      parameters.push(visibilitySchema.parse(filters.visibility));
    }
    if (filters.category !== undefined) {
      const category = filters.category.trim();
      if (category === "") throw new Error("category must not be empty");
      clauses.push("category = ?");
      parameters.push(category);
    }
    // The inactive markers are filtered independently so the UI can review
    // superseded and retired cards separately (spec/feature/operations.md §5).
    if (!filters.includeSuperseded) clauses.push(notSupersededCondition());
    if (!filters.includeRetired) clauses.push(notRetiredCondition());
    if (!filters.includeDiscarded) clauses.push(notDiscardedCondition());
    if (filters.tag !== undefined) {
      const tag = filters.tag.trim();
      if (tag === "") throw new Error("tag must not be empty");
      clauses.push("EXISTS (SELECT 1 FROM json_each(clone_cards.tags) WHERE value = ?)");
      parameters.push(tag);
    }
    if (filters.query !== undefined) {
      const query = filters.query.trim();
      if (query === "") throw new Error("query must not be empty");
      clauses.push("(situation LIKE ? OR judgment LIKE ? OR rationale LIKE ?)");
      const like = `%${query}%`;
      parameters.push(like, like, like);
    }
    const where = clauses.length === 0 ? "" : `WHERE ${clauses.join(" AND ")}`;
    const orderBy = buildOrderBy(filters.sort ?? "createdAt", filters.order ?? "desc");
    parameters.push(limit, offset);
    const rows = this.#database
      .prepare<unknown[], CloneCardRow>(
        `SELECT ${CLONE_CARD_COLUMNS}
         FROM clone_cards ${where}
         ORDER BY ${orderBy}
         LIMIT ? OFFSET ?`,
      )
      .all(...parameters);
    return rows.map(mapCloneCardRow);
  }

  /** Cards retired in favour of the given card (`superseded_by` = id). */
  public listSupersededByCardId(id: string): CloneCard[] {
    const rows = this.#database
      .prepare<[string], CloneCardRow>(
        `SELECT ${CLONE_CARD_COLUMNS}
         FROM clone_cards WHERE superseded_by = ?
         ORDER BY created_at ASC, id ASC`,
      )
      .all(id);
    return rows.map(mapCloneCardRow);
  }

  public listPageAfterId(afterId: string | null, limit: number): CloneCard[] {
    assertPaginationInteger(limit, "limit", 1);
    const rows =
      afterId === null
        ? this.#database
            .prepare<[number], CloneCardRow>(
              `SELECT ${CLONE_CARD_COLUMNS}
               FROM clone_cards ORDER BY id ASC LIMIT ?`,
            )
            .all(limit)
        : this.#database
            .prepare<[string, number], CloneCardRow>(
              `SELECT ${CLONE_CARD_COLUMNS}
               FROM clone_cards WHERE id > ? ORDER BY id ASC LIMIT ?`,
            )
            .all(afterId, limit);
    return rows.map(mapCloneCardRow);
  }

  public count(options: CardCountOptions = {}): number {
    const conditions: string[] = [];
    if (!options.includeSuperseded) conditions.push(notSupersededCondition());
    if (!options.includeRetired) conditions.push(notRetiredCondition());
    if (!options.includeDiscarded) conditions.push(notDiscardedCondition());
    const where = conditions.length === 0 ? "" : ` WHERE ${conditions.join(" AND ")}`;
    const row = this.#database
      .prepare<[], { count: number }>(`SELECT count(*) AS count FROM clone_cards${where}`)
      .get();
    if (row === undefined) throw new Error("Card count query returned no row");
    return row.count;
  }

  /**
   * Resolves the stored retirement timestamp from the caller's intent. Retiring
   * an already retired card keeps the original timestamp — a repeated retire is
   * a no-op, not a fresh retirement — and reactivation clears it.
   */
  #nextRetiredAt(card: CloneCard, retired: boolean | undefined): number | null {
    if (retired === undefined) return card.retiredAt;
    if (!retired) return null;
    return card.retiredAt ?? this.#clock();
  }

  #assertSupersedeChain(cardId: string, replacementId: string | null): void {
    let nextId = replacementId;
    const visited = new Set<string>();
    while (nextId !== null) {
      if (nextId === cardId) {
        throw new Error(`supersededBy would create a cycle for card ${cardId}`);
      }
      if (visited.has(nextId)) {
        throw new Error(`supersededBy chain already contains a cycle at card ${nextId}`);
      }
      visited.add(nextId);
      const replacement = this.getById(nextId);
      if (replacement === null) {
        throw new Error(`Superseding card not found: ${nextId}`);
      }
      nextId = replacement.supersededBy;
    }
  }
}
