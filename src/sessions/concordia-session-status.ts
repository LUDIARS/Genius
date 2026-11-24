import { normalizeLoopbackHttpUrl } from "../config/loopback-url.js";

/**
 * Concordia が持つセッションの終了状態 (spec/feature/operations.md §14)。
 *
 * - `ended`: Concordia が終端状態 (`ended` / `lost` / `abandoned`) と答えた。
 * - `live`: まだ終わっていない (`active` / `blocked`)。
 * - `unknown`: 届かない・未登録 (404)・想定外の応答。終了扱いにしない — 確かめられ
 *   なかったものを捨てると、まだ答えが来るかもしれない判断を失う。
 */
export type SessionEndState =
  | { readonly state: "ended"; readonly status: string }
  | { readonly state: "live"; readonly status: string }
  | { readonly state: "unknown"; readonly reason: string };

export interface SessionStatusLookup {
  lookup(sessionId: string): Promise<SessionEndState>;
}

/** Concordia `SessionStatus` のうち「もう人間の答えが来ない」状態。 */
const TERMINAL_STATUSES = new Set(["ended", "lost", "abandoned"]);
const LIVE_STATUSES = new Set(["active", "blocked"]);
const DEFAULT_TIMEOUT_MS = 5_000;
/** Cc の session id は Lictor の `lictor-<uuid>`。経路へ載せる前に形を確かめる。 */
const SESSION_ID_PATTERN = /^[A-Za-z0-9][A-Za-z0-9._-]{0,127}$/;

export interface ConcordiaSessionStatusClientOptions {
  /** loopback のみ許可 (genius.config.json notify.concordiaBaseUrl)。 */
  baseUrl: string;
  fetch?: typeof globalThis.fetch;
  timeoutMs?: number;
}

/**
 * `GET /v1/sessions/:id` (Concordia の正本 `src/api/sessions/lifecycle.ts`) で
 * セッションが終わったかを引く。応答の `session.status` だけを読み、本文・
 * イベントは使わない。失敗は投げずに `unknown` + 理由で返す — 呼び出し側は
 * 理由をログに出し、discard しない側へ倒す。
 */
export class ConcordiaSessionStatusClient implements SessionStatusLookup {
  readonly #baseUrl: string;
  readonly #fetch: typeof globalThis.fetch;
  readonly #timeoutMs: number;

  constructor(options: ConcordiaSessionStatusClientOptions) {
    this.#baseUrl = normalizeLoopbackHttpUrl(options.baseUrl, "notify.concordiaBaseUrl");
    this.#fetch = options.fetch ?? globalThis.fetch;
    this.#timeoutMs = options.timeoutMs ?? DEFAULT_TIMEOUT_MS;
  }

  async lookup(sessionId: string): Promise<SessionEndState> {
    if (!SESSION_ID_PATTERN.test(sessionId)) {
      return { state: "unknown", reason: "session id has an unexpected shape" };
    }
    const url = new URL(`/v1/sessions/${encodeURIComponent(sessionId)}`, this.#baseUrl);
    let response: Response;
    try {
      response = await this.#fetch(url, {
        method: "GET",
        redirect: "error",
        signal: AbortSignal.timeout(this.#timeoutMs),
      });
    } catch (error) {
      const detail = error instanceof Error ? error.message : String(error);
      return { state: "unknown", reason: `Concordia unreachable: ${detail}` };
    }
    if (response.status === 404) {
      return { state: "unknown", reason: "Concordia does not know the session (404)" };
    }
    if (!response.ok) {
      return { state: "unknown", reason: `Concordia answered HTTP ${response.status}` };
    }
    let payload: unknown;
    try {
      payload = await response.json();
    } catch {
      return { state: "unknown", reason: "Concordia returned a non-JSON session response" };
    }
    const status = readStatus(payload);
    if (status === null) {
      return { state: "unknown", reason: "Concordia session response has no status" };
    }
    if (TERMINAL_STATUSES.has(status)) return { state: "ended", status };
    if (LIVE_STATUSES.has(status)) return { state: "live", status };
    return { state: "unknown", reason: `Concordia reported an unrecognised status: ${status}` };
  }
}

function readStatus(payload: unknown): string | null {
  if (typeof payload !== "object" || payload === null) return null;
  const session = (payload as { session?: unknown }).session;
  if (typeof session !== "object" || session === null) return null;
  const status = (session as { status?: unknown }).status;
  return typeof status === "string" ? status : null;
}
