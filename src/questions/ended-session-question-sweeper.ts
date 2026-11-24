import type { CloneCard } from "../domain/card.js";
import type { DiscardReason } from "../domain/discard.js";
import type { SessionEndState, SessionStatusLookup } from "../sessions/concordia-session-status.js";
import type { SessionOriginResolver } from "../sessions/transcript-session-origins.js";
import { splitCardPairId } from "./question-queue-repository.js";
import type { QuestionQueueEntry } from "./types.js";

export interface SweepQueuePort {
  list(input: { status: "open"; limit: number; offset: number }): QuestionQueueEntry[];
  discard(id: string, reason: DiscardReason): boolean;
}

export interface EndedSessionQuestionSweeperOptions {
  queue: SweepQueuePort;
  cards: { getById(id: string): CloneCard | null };
  origins: SessionOriginResolver;
  sessions: SessionStatusLookup;
  warningSink?: (message: string) => void;
}

export interface QuestionSweepResult {
  discarded: number;
  /** 元のセッションを特定できない・終了を確かめられなかったため残した数。 */
  unconfirmed: number;
}

const PAGE_SIZE = 200;
const DISCARD_REASON: DiscardReason = "ended-session";

/**
 * 元のセッションが終わっていて回答の見込みが無い open 質問を discarded にし、
 * `questions.maxOpen` の枠を空ける (spec/feature/operations.md §14)。
 *
 * 質問の元セッション = 根拠カード (`card` / `card-context` / `card-pair`) の
 * 出典 transcript の Concordia session。次の全部を満たす質問だけを外す:
 *
 * - カードの根拠を 1 つ以上持つ (query_log / category だけの質問はセッション由来でない)。
 * - 根拠カードすべてで元のセッションを特定でき、Concordia が終端状態と答えた。
 *   1 枚でも不明・未確認なら残す (unknown を終了扱いにしない)。
 * - 回答行が無い (discard の条件付き UPDATE が保証する)。
 *
 * @implements SPEC-GENIUS-ENDED-SESSION-DISCARD
 */
export class EndedSessionQuestionSweeper {
  readonly #queue: SweepQueuePort;
  readonly #cards: { getById(id: string): CloneCard | null };
  readonly #origins: SessionOriginResolver;
  readonly #sessions: SessionStatusLookup;
  readonly #warningSink: (message: string) => void;

  constructor(options: EndedSessionQuestionSweeperOptions) {
    this.#queue = options.queue;
    this.#cards = options.cards;
    this.#origins = options.origins;
    this.#sessions = options.sessions;
    this.#warningSink = options.warningSink ?? ((message) => process.stderr.write(`${message}\n`));
  }

  async sweep(): Promise<QuestionSweepResult> {
    const open = this.#listAllOpen();
    // 1 回の sweep の中では同じセッションを何度も問い合わせない。
    const statuses = new Map<string, Promise<SessionEndState>>();
    const unknownReasons = new Set<string>();
    let discarded = 0;
    let unconfirmed = 0;

    for (const question of open) {
      const cardIds = cardTargetIds(question);
      if (cardIds.length === 0) continue;
      let verdict: boolean;
      try {
        verdict = await this.#allOriginsEnded(cardIds, statuses, unknownReasons);
      } catch (error) {
        // transcript が消えた・読めない等。その質問は確かめられないので残し、理由は出す。
        const detail = error instanceof Error ? error.message : String(error);
        unknownReasons.add(`origin lookup failed: ${detail}`);
        verdict = false;
      }
      if (!verdict) {
        unconfirmed += 1;
        continue;
      }
      if (this.#queue.discard(question.id, DISCARD_REASON)) discarded += 1;
    }

    if (discarded > 0) {
      this.#warningSink(`[questions] discarded ${discarded} open question(s) whose sessions have ended`);
    }
    for (const reason of unknownReasons) {
      this.#warningSink(`[questions] kept open questions; session end not confirmed: ${reason}`);
    }
    return { discarded, unconfirmed };
  }

  #listAllOpen(): QuestionQueueEntry[] {
    const all: QuestionQueueEntry[] = [];
    for (let offset = 0; ; offset += PAGE_SIZE) {
      const page = this.#queue.list({ status: "open", limit: PAGE_SIZE, offset });
      all.push(...page);
      if (page.length < PAGE_SIZE) return all;
    }
  }

  async #allOriginsEnded(
    cardIds: readonly string[],
    statuses: Map<string, Promise<SessionEndState>>,
    unknownReasons: Set<string>,
  ): Promise<boolean> {
    for (const cardId of cardIds) {
      const card = this.#cards.getById(cardId);
      if (card === null) return false;
      const sessionId = await this.#origins.sessionIdForSourceRef(card.sourceRef);
      if (sessionId === null) return false;
      let pending = statuses.get(sessionId);
      if (pending === undefined) {
        pending = this.#sessions.lookup(sessionId);
        statuses.set(sessionId, pending);
      }
      const status = await pending;
      if (status.state === "unknown") unknownReasons.add(status.reason);
      if (status.state !== "ended") return false;
    }
    return true;
  }
}

function cardTargetIds(question: QuestionQueueEntry): string[] {
  const ids = new Set<string>();
  for (const target of question.targets) {
    if (target.kind === "card" || target.kind === "card-context") ids.add(target.id);
    if (target.kind === "card-pair") for (const id of splitCardPairId(target.id)) ids.add(id);
  }
  return [...ids];
}
