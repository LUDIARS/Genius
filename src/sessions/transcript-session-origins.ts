import type { SourceName } from "../readers/source-reader.js";

/** transcript を読める reader のうち、Concordia session id を引けるもの。 */
export interface TranscriptSessionPort {
  concordiaSessionIdFor(locator: string): Promise<string | null>;
}

/** カードの sourceRef から元の Concordia session を引く (spec/feature/operations.md §14)。 */
export interface SessionOriginResolver {
  sessionIdForSourceRef(sourceRef: string): Promise<string | null>;
}

/**
 * 蒸留カードの sourceRef は `<source>:<locator>#card-sha256-...`
 * (distillation-service の contentAnchoredSourceRef)。source が transcript を読める
 * reader に当たるときだけ、その locator の transcript から session id を引く。
 * それ以外 (memory・review・interview 回答・手入力) は元のセッションを持たないので null。
 */
export class TranscriptSessionOrigins implements SessionOriginResolver {
  readonly #ports: ReadonlyMap<SourceName, TranscriptSessionPort>;

  constructor(ports: ReadonlyMap<SourceName, TranscriptSessionPort>) {
    this.#ports = ports;
  }

  async sessionIdForSourceRef(sourceRef: string): Promise<string | null> {
    const separator = sourceRef.indexOf(":");
    if (separator <= 0) return null;
    const port = this.#ports.get(sourceRef.slice(0, separator) as SourceName);
    if (port === undefined) return null;
    const anchor = sourceRef.indexOf("#", separator + 1);
    const locator = sourceRef.slice(separator + 1, anchor === -1 ? undefined : anchor);
    if (locator.length === 0) return null;
    return port.concordiaSessionIdFor(locator);
  }
}
