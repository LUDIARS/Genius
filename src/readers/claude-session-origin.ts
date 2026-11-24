import { createReadStream } from "node:fs";
import { createInterface } from "node:readline";

/**
 * Lictor で包んだ Claude Code セッションの transcript JSONL から、Concordia の
 * session id (`lictor-<uuid>`) を取り出す (spec/feature/operations.md §14)。
 *
 * Claude の JSONL ファイル名は Claude 側の session uuid で Concordia の id とは
 * 別物。手掛かりは `attachment.type = "environment"` 記録の
 * `snapshot.additionalWorkingDirectories` に Lictor が足す
 * `.../lictor/sessions/lictor-<uuid>` の作業ディレクトリだけで、本文中の
 * `lictor-...` (親セッションの id などが混ざる) は使わない。
 *
 * 見つからない・複数の id が出る場合は null (= 特定できない)。null は「終了を
 * 確かめられない」として discard しない側へ倒れる。
 */
const LICTOR_SESSION_DIRECTORY = /[\\/]lictor[\\/]sessions[\\/](lictor-[0-9a-f]{8}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{12})[\\/]*$/i;

/**
 * environment 記録は transcript の冒頭 (起動直後の数行) に出る。全文を二度読まない
 * ように走査行数を絞る。
 */
export const SESSION_ORIGIN_PROBE_MAX_LINES = 500;

export async function probeClaudeConcordiaSessionId(
  absolutePath: string,
  maxLines: number = SESSION_ORIGIN_PROBE_MAX_LINES,
): Promise<string | null> {
  const input = createReadStream(absolutePath, { encoding: "utf8" });
  const lines = createInterface({ input, crlfDelay: Number.POSITIVE_INFINITY });
  const ids = new Set<string>();
  let lineNumber = 0;
  let sawEnvironment = false;
  try {
    for await (const line of lines) {
      lineNumber += 1;
      if (lineNumber > maxLines) break;
      const found = sessionIdsInLine(line);
      if (found === null) continue;
      sawEnvironment = true;
      for (const id of found) ids.add(id);
    }
  } finally {
    lines.close();
    input.destroy();
  }
  if (!sawEnvironment || ids.size !== 1) return null;
  const [only] = ids;
  return only ?? null;
}

/** null = environment 記録ではない行。 */
function sessionIdsInLine(line: string): string[] | null {
  if (!line.includes("\"environment\"")) return null;
  let record: unknown;
  try {
    record = JSON.parse(line.charCodeAt(0) === 0xfeff ? line.slice(1) : line);
  } catch {
    // 壊れた行は transcript 本体の stream が SourceReaderError で報告する。
    // ここは id の手掛かり探しなので、その行を手掛かりにしないだけにする。
    return null;
  }
  const attachment = isRecord(record) ? record.attachment : null;
  if (!isRecord(attachment) || attachment.type !== "environment") return null;
  const snapshot = attachment.snapshot;
  const directories = isRecord(snapshot) ? snapshot.additionalWorkingDirectories : null;
  if (!Array.isArray(directories)) return [];
  return directories.flatMap((directory) => {
    if (typeof directory !== "string") return [];
    const match = LICTOR_SESSION_DIRECTORY.exec(directory);
    return match?.[1] === undefined ? [] : [match[1].toLowerCase()];
  });
}

function isRecord(value: unknown): value is Record<string, unknown> {
  return typeof value === "object" && value !== null && !Array.isArray(value);
}

/** `SourceDocument.metadata` 上の Concordia session id のキー。値は string か null。 */
export const CONCORDIA_SESSION_ID_METADATA_KEY = "concordiaSessionId";

/** 1 transcript ファイルから Concordia session id を引く関数。 */
export type ConcordiaSessionProbe = (absolutePath: string) => Promise<string | null>;
