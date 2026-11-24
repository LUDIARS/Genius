/**
 * discard 済みカード (spec/feature/operations.md §14) への評価・成果・席の書き込みの拒否。
 *
 * discard 済みは人間の判断を持たない材料なので、評価や成果を積むと学習経路へ
 * 戻ってしまう。黙って受けずに型で分け、HTTP では 409 にする。
 */
export class CardDiscardedError extends Error {
  constructor(cardId: string) {
    super(`Card is discarded and accepts no feedback, outcome, or seat decision: ${cardId}`);
    this.name = "CardDiscardedError";
  }
}
