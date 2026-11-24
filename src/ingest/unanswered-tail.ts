import type { SourceDocumentContent } from "../readers/source-reader.js";

/**
 * transcript 末尾の「人間の答えが無いまま終わった判断」を見つけて切り分ける
 * (spec/feature/operations.md §14)。
 *
 * 入力は reader が整形した会話 turn (`[user]\n...` / `[assistant]\n...`) の列。
 * 最後の user turn より後ろ (= 末尾) に、人間へ選択・判断を求める `ask` マーカー
 * (Lictor のリモート回答プロトコル、```ask フェンス) を含む assistant turn が
 * あれば、その末尾は「答えの無い判断」とみなす。
 *
 * 判定は保守的に倒す: hook 由来の user 記録なども user turn として数えるので、
 * 末尾の直後に何かしら user 記録があれば「答えがあった」側になる。誤って
 * 人間の判断を捨てるより、未回答を拾い損ねる方を選ぶ。
 */
const ASK_MARKER = /```ask[ \t]*\r?\n/;

export interface UnansweredTail {
  /** 最後の user turn の位置 (0 起点)。user turn が無ければ -1。 */
  readonly lastUserTurnIndex: number;
  readonly turnCount: number;
}

/**
 * 末尾に答えの無い ask があれば、その位置情報を返す。無ければ null。
 * 本文は保持しない (Tier 2 transcript は materialize しない)。
 */
export async function findUnansweredTail(
  content: SourceDocumentContent,
): Promise<UnansweredTail | null> {
  let index = 0;
  let lastUserTurnIndex = -1;
  let tailHasAsk = false;
  for await (const turn of turnsOf(content)) {
    if (turn.startsWith("[user]")) {
      lastUserTurnIndex = index;
      tailHasAsk = false;
    } else if (turn.startsWith("[assistant]") && ASK_MARKER.test(turn)) {
      tailHasAsk = true;
    }
    index += 1;
  }
  return tailHasAsk ? { lastUserTurnIndex, turnCount: index } : null;
}

/**
 * turn 列のうち `[start, end)` だけを流す、再生可能な content。元の content が
 * 再生可能 (reader の transcript は反復のたびにファイルを読み直す) であることに依る。
 */
export function sliceTurns(
  content: SourceDocumentContent,
  start: number,
  end: number,
): AsyncIterable<string> {
  return {
    [Symbol.asyncIterator](): AsyncIterator<string> {
      return sliced(content, start, end)[Symbol.asyncIterator]();
    },
  };
}

async function* sliced(
  content: SourceDocumentContent,
  start: number,
  end: number,
): AsyncGenerator<string> {
  let index = 0;
  for await (const turn of turnsOf(content)) {
    if (index >= end) return;
    if (index >= start) yield turn;
    index += 1;
  }
}

/** 文字列 content は 1 turn として扱う (Tier 1 の markdown は turn 構造を持たない)。 */
async function* turnsOf(content: SourceDocumentContent): AsyncGenerator<string> {
  if (typeof content === "string") {
    yield content;
    return;
  }
  yield* content;
}
