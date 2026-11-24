import type {
  DiscardedDistillationResult,
  DistillationResult,
} from "../distill/distillation-service.js";
import type { DiscardReason } from "../domain/discard.js";
import { CONCORDIA_SESSION_ID_METADATA_KEY } from "../readers/claude-session-origin.js";
import type { SourceDocument } from "../readers/source-reader.js";
import type { SessionStatusLookup } from "../sessions/concordia-session-status.js";
import type { DocumentDistiller } from "./ingest-contracts.js";
import { findUnansweredTail, sliceTurns } from "./unanswered-tail.js";

/** 通常の蒸留と、最初から discarded で保存する蒸留の両方を持つ蒸留器。 */
export interface DiscardCapableDistiller extends DocumentDistiller {
  distillDiscarded(
    document: SourceDocument,
    reason: DiscardReason,
  ): Promise<DiscardedDistillationResult>;
}

export interface EndedSessionDistillerOptions {
  inner: DiscardCapableDistiller;
  sessions: SessionStatusLookup;
  warningSink?: (message: string) => void;
}

const DISCARD_REASON: DiscardReason = "ended-session";

/**
 * 終了したセッション由来の「人間の答えが無い判断」を学習へ入れない
 * (spec/feature/operations.md §14、2026-11-24 neco 指示)。
 *
 * 文書が次の 3 条件を全部満たすときだけ振る舞いを変える。どれか 1 つでも
 * 欠ければ従来どおり全文を通常の蒸留へ渡す。
 *
 * 1. reader が Concordia session id を特定できた (`metadata.concordiaSessionId`)。
 * 2. transcript 末尾 (最後の user turn より後) に答えの無い `ask` がある。
 * 3. Concordia が `GET /v1/sessions/:id` でそのセッションを終端状態と答えた。
 *    届かない・未登録・想定外の応答は「終了を確かめられない」で、discard しない。
 *
 * 満たしたときは、最後の user turn までを通常どおり蒸留し、末尾だけを
 * discarded として保存する。末尾から作ったカードは活性にならないので、検索・
 * 照会・公開・蒸留の重複判定・質問の材料のどれにも出ない。
 *
 * @implements SPEC-GENIUS-ENDED-SESSION-DISCARD
 */
export class EndedSessionDistiller implements DocumentDistiller {
  readonly #inner: DiscardCapableDistiller;
  readonly #sessions: SessionStatusLookup;
  readonly #warningSink: (message: string) => void;

  constructor(options: EndedSessionDistillerOptions) {
    this.#inner = options.inner;
    this.#sessions = options.sessions;
    this.#warningSink = options.warningSink ?? ((message) => process.stderr.write(`${message}\n`));
  }

  async distill(document: SourceDocument): Promise<DistillationResult> {
    const sessionId = document.metadata[CONCORDIA_SESSION_ID_METADATA_KEY];
    if (typeof sessionId !== "string") return this.#inner.distill(document);

    const tail = await findUnansweredTail(document.content);
    if (tail === null) return this.#inner.distill(document);

    const session = await this.#sessions.lookup(sessionId);
    if (session.state !== "ended") {
      if (session.state === "unknown") {
        this.#warningSink(
          `[ingest] ${document.sourceRef} ends with an unanswered ask but session ${sessionId} `
            + `could not be confirmed as ended (${session.reason}); distilled as usual`,
        );
      }
      return this.#inner.distill(document);
    }

    const answeredEnd = tail.lastUserTurnIndex + 1;
    const answered = answeredEnd > 0
      ? await this.#inner.distill({ ...document, content: sliceTurns(document.content, 0, answeredEnd) })
      : { cardsCreated: 0, cardsMerged: 0 };
    const discarded = await this.#inner.distillDiscarded(
      { ...document, content: sliceTurns(document.content, answeredEnd, tail.turnCount) },
      DISCARD_REASON,
    );
    this.#warningSink(
      `[ingest] ${document.sourceRef}: session ${sessionId} is ${session.status} with an unanswered ask; `
        + `${discarded.cardsDiscarded} card(s) from the unanswered tail stored as discarded`,
    );
    return answered;
  }
}
