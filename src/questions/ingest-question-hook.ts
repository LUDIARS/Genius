import type {
  IngestCompletionHook,
  IngestRunQuestions,
} from "../ingest/ingest-contracts.js";
import type { SqliteQueryLogStore } from "../query/query-log-store.js";
import type { QuestionGenerationService } from "./question-generation-service.js";

export interface IngestQuestionHookOptions {
  questions: QuestionGenerationService;
  /**
   * null = 終了したセッション由来の質問の discard を回さない (Concordia 未設定)。
   * 有効なら生成の前に回し、答えの見込みが無い質問で maxOpen が埋まるのを防ぐ
   * (spec/feature/operations.md §14)。
   */
  endedSessionSweeper?: { sweep(): Promise<{ discarded: number; unconfirmed: number }> } | null;
  /** null = query_log 無効。有効なら保持期間切れを ingest ごとに落とす。 */
  queryLog?: SqliteQueryLogStore | null;
  retentionDays?: number | null;
  /** null = Discord 経路無効 (Q6)。有効なら生成後に送信と返信取り込みを回す。 */
  relay?: { run(): Promise<{ asked: number; answered: number }> } | null;
  /**
   * null = 「結果は?」の後日配信が無効 (spec/feature/judgment-outcome.md §3)。
   * 補完質問と同じ genius チャンネルを使うので、同じ ingest 完了時に回す。
   */
  outcomeFollowups?: { run(): Promise<{ asked: number; recorded: number }> } | null;
  warningSink?: (message: string) => void;
}

/**
 * Q8 — ingest 完了後の後処理 (spec/feature/active-questioning.md §5)。
 *
 * `completed` と `completed-with-errors` の双方で走る。取りこぼしのある run でも
 * 取り込めた分については穴が動いているので、エラーを理由に質問生成を止めない。
 *
 * query_log の保持期間削除もここで行う。起動時の削除だけだと ingest が止まって
 * いる間に保持期間が無制限に伸びる (§1.2)。削除の失敗は質問生成を巻き込まない。
 *
 * @implements SPEC-GENIUS-ACTIVE-QUESTION-INGEST
 */
export class IngestQuestionHook implements IngestCompletionHook {
  readonly #questions: QuestionGenerationService;
  readonly #endedSessionSweeper: { sweep(): Promise<{ discarded: number; unconfirmed: number }> } | null;
  readonly #queryLog: SqliteQueryLogStore | null;
  readonly #retentionDays: number | null;
  readonly #relay: { run(): Promise<{ asked: number; answered: number }> } | null;
  readonly #outcomeFollowups: { run(): Promise<{ asked: number; recorded: number }> } | null;
  readonly #warningSink: (message: string) => void;

  constructor(options: IngestQuestionHookOptions) {
    this.#questions = options.questions;
    this.#endedSessionSweeper = options.endedSessionSweeper ?? null;
    this.#queryLog = options.queryLog ?? null;
    this.#retentionDays = options.retentionDays ?? null;
    this.#relay = options.relay ?? null;
    this.#outcomeFollowups = options.outcomeFollowups ?? null;
    this.#warningSink = options.warningSink ?? ((message) => process.stderr.write(`${message}\n`));
  }

  async onRunCompleted(): Promise<IngestRunQuestions> {
    this.#pruneQueryLog();
    await this.#sweepEndedSessions();
    try {
      const result = await this.#questions.generate();
      return { created: result.created.length, openCount: result.openCount };
    } finally {
      // Existing replies remain useful even when this run could not generate
      // new questions, so collection must not share generation's failure fate.
      await this.#relayToDiscord();
      await this.#runOutcomeFollowups();
    }
  }

  /**
   * 「結果は?」の配信と返信取り込み。補完質問の relay とは独立に失敗させる
   * (片方の障害でもう片方を止めない)。
   * @implements SPEC-GENIUS-OUTCOME-FOLLOWUP
   */
  async #runOutcomeFollowups(): Promise<void> {
    if (this.#outcomeFollowups === null) return;
    try {
      const { asked, recorded } = await this.#outcomeFollowups.run();
      if (asked > 0 || recorded > 0) {
        this.#warningSink(`[outcome] follow-ups: asked ${asked}, recorded ${recorded}`);
      }
    } catch (error) {
      const detail = error instanceof Error ? error.message : String(error);
      this.#warningSink(`[outcome] follow-up relay failed: ${detail}`);
    }
  }

  /**
   * Discord への送信と返信取り込み。ここが失敗しても質問は WebUI に残るので、
   * 生成の結果は返す (片方の経路の障害で両方止めない — §3.2)。
   */
  async #relayToDiscord(): Promise<void> {
    if (this.#relay === null) return;
    try {
      const { asked, answered } = await this.#relay.run();
      if (asked > 0 || answered > 0) {
        this.#warningSink(`[questions] Discord: asked ${asked}, answered ${answered}`);
      }
    } catch (error) {
      const detail = error instanceof Error ? error.message : String(error);
      this.#warningSink(`[questions] Discord relay failed: ${detail}`);
    }
  }

  /**
   * 生成より先に回して、終了したセッション由来の質問が占めていた枠を今回の生成に
   * 使えるようにする。失敗しても生成は止めない (従来どおり枠の分だけ作る)。
   */
  async #sweepEndedSessions(): Promise<void> {
    if (this.#endedSessionSweeper === null) return;
    try {
      await this.#endedSessionSweeper.sweep();
    } catch (error) {
      const detail = error instanceof Error ? error.message : String(error);
      this.#warningSink(`[questions] ended-session sweep failed: ${detail}`);
    }
  }

  #pruneQueryLog(): void {
    if (this.#queryLog === null || this.#retentionDays === null) return;
    try {
      const deleted = this.#queryLog.deleteExpired(this.#retentionDays);
      if (deleted > 0) {
        this.#warningSink(`[query-log] deleted ${deleted} entries past ${this.#retentionDays} days`);
      }
    } catch (error) {
      const detail = error instanceof Error ? error.message : String(error);
      this.#warningSink(`[query-log] retention delete failed after ingest: ${detail}`);
    }
  }
}
