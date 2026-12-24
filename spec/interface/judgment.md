---
type: interface
title: "評価、結果、席の API"
description: "カードの評価、判断の結果 (outcome)、席の提案の API。"
service: genius
domain: judgment-outcome
status: draft
related:
  - ./README.md
  - ./api.md
  - ../feature/card-feedback.md
  - ../feature/judgment-outcome.md
  - ../feature/outcome-lifelog.md
updated: 2026-12-25
---

# 評価、結果、席の API

語の意味は [card-feedback.md](../feature/card-feedback.md)、[judgment-outcome.md](../feature/judgment-outcome.md)、
[outcome-lifelog.md](../feature/outcome-lifelog.md) を正とする。破棄されたカードへの書き込みは、どれも `GENIUS_CARD_DISCARDED` で断る。

## card.feedback.record

| 項目 | 内容 |
|---|---|
| 目的 | 使ったカードが役に立ったかを残す |
| 口 | サービス間 transport (番号は未割り当て)。今は `POST /api/clone/cards/:id/feedback` |
| 版 | 1 |
| 認証と認可 | 一覧の「共通の決まり」 |
| 副作用 | 評価を足す。悪い評価が続くとカードを退役させる |
| 使う相手 | `browser`、`cli`、`mcp` |
| `waitMs` | 1000 |
| 同時に進める数 | 一覧の「共通の決まり」 |

要求: [api.md](./api.md) の `/api/clone/cards/:id/feedback` の行と同じ。`mcp` は `publicOnly: true` を必ず付ける。

応答: `feedbackId, summary, archived`。

| `code` | `retryable` | 条件 | 復旧 |
|---|---|---|---|
| `GENIUS_CARD_NOT_FOUND` | 0 | カードが無い | 一覧を読み直す |
| `GENIUS_CARD_DISCARDED` | 0 | 破棄されたカード | 書かない |
| `GENIUS_FORBIDDEN` | 0 | `publicOnly` で sensitive のカード | 対象を変える |

| 入力・状況 | 期待結果 |
|---|---|
| 4 つの語のどれか | 保存し、集計を返す |
| `mcp` から sensitive のカード | `GENIUS_FORBIDDEN`。有ることも教えない文にする |

## card.feedback.read

| 項目 | 内容 |
|---|---|
| 目的 | カードの評価を読む |
| 口 | サービス間 transport (番号は未割り当て)。今は `GET /api/clone/cards/:id/feedback` |
| 版 | 1 |
| 認証と認可 | 一覧の「共通の決まり」 |
| 副作用 | なし |
| 使う相手 | `browser` |
| `waitMs` | 1000 |
| 同時に進める数 | 一覧の「共通の決まり」 |

要求: `cardId` (Id、必須)。

応答: `summary, recent, archivedByFeedback`。`recent` のメモは外へ出さない。

| `code` | `retryable` | 条件 | 復旧 |
|---|---|---|---|
| `GENIUS_CARD_NOT_FOUND` | 0 | カードが無い | 一覧を読み直す |

| 入力・状況 | 期待結果 |
|---|---|
| 評価の無いカード | 件数は 0 |

## card.outcome.record

| 項目 | 内容 |
|---|---|
| 目的 | 判断の結果を残す |
| 口 | サービス間 transport (番号は未割り当て)。今は `PUT /api/clone/cards/:id/outcome` |
| 版 | 1 |
| 認証と認可 | 一覧の「共通の決まり」 |
| 副作用 | 結果を上書きする |
| 使う相手 | `browser`、`cli` |
| `waitMs` | 1000 |
| 同時に進める数 | 一覧の「共通の決まり」 |

要求: [api.md](./api.md) の `PUT …/cards/:id/outcome` の行と同じ。

応答: 保存した結果。

| `code` | `retryable` | 条件 | 復旧 |
|---|---|---|---|
| `GENIUS_CARD_NOT_FOUND` | 0 | カードが無い | 一覧を読み直す |
| `GENIUS_CARD_DISCARDED` | 0 | 破棄されたカード | 書かない |

| 入力・状況 | 期待結果 |
|---|---|
| 二度書く | 後の値になる |
| 無いカード | `GENIUS_CARD_NOT_FOUND` |

## card.outcome.read

| 項目 | 内容 |
|---|---|
| 目的 | 判断の結果を読む |
| 口 | サービス間 transport (番号は未割り当て)。今は `GET /api/clone/cards/:id/outcome` |
| 版 | 1 |
| 認証と認可 | 一覧の「共通の決まり」 |
| 副作用 | なし |
| 使う相手 | `browser`、`cli` |
| `waitMs` | 1000 |
| 同時に進める数 | 一覧の「共通の決まり」 |

要求: `cardId` (Id、必須)。

応答: `outcome` (無ければ `null`)。

| `code` | `retryable` | 条件 | 復旧 |
|---|---|---|---|
| `GENIUS_CARD_NOT_FOUND` | 0 | カードが無い | 一覧を読み直す |

| 入力・状況 | 期待結果 |
|---|---|
| 未記入 | `null` |

## outcome.stats.read

| 項目 | 内容 |
|---|---|
| 目的 | 席ごとの一致率を読む |
| 口 | サービス間 transport (番号は未割り当て)。今は `GET /api/clone/stats/outcome` |
| 版 | 1 |
| 認証と認可 | 一覧の「共通の決まり」 |
| 副作用 | なし |
| 使う相手 | `browser`、`cli` |
| `waitMs` | 1000 |
| 同時に進める数 | 一覧の「共通の決まり」 |

要求: [api.md](./api.md) の `/api/clone/stats/outcome` の行と同じ。

応答: `total, match, mismatch, bySeat`。率は、件数から呼び出し元が出す (transport は小数を運ばない)。

固有の拒否は無い。

| 入力・状況 | 期待結果 |
|---|---|
| 0 件 | 件数は 0 |

## outcome.proposal.list

| 項目 | 内容 |
|---|---|
| 目的 | 行動の記録から作った、結果の案を読む |
| 口 | サービス間 transport (番号は未割り当て)。今は `GET /api/clone/outcome-proposals` |
| 版 | 1 |
| 認証と認可 | 一覧の「共通の決まり」 |
| 副作用 | なし |
| 使う相手 | `cli` |
| `waitMs` | 1000 |
| 同時に進める数 | 一覧の「共通の決まり」 |

要求: `status` (`proposed`、`confirmed`、`rejected`、任意)、`limit` (1〜500)、`offset`。

応答: `proposals`。

外へ転送してよいのは、`evidenceSummary`、`verdict`、`confidence` だけ。

固有の拒否は無い。

| 入力・状況 | 期待結果 |
|---|---|
| `status=proposed` | 決めていない案だけ |

## outcome.proposal.decide

| 項目 | 内容 |
|---|---|
| 目的 | 結果の案を、認める、直す、断る |
| 口 | サービス間 transport (番号は未割り当て)。今は `POST /api/clone/outcome-proposals/:cardId/decision` |
| 版 | 1 |
| 認証と認可 | 一覧の「共通の決まり」 |
| 副作用 | 案の状態を変え、認めたら結果を保存する |
| 使う相手 | `cli` |
| `waitMs` | 1000 |
| 同時に進める数 | 一覧の「共通の決まり」 |

要求: `cardId`、`action` (`confirm`、`reject`、`correct`)、`by`、`via`。`correct` は `verdict`、`adoptedDecision`、`actualResult` も必須。

応答: `proposal, outcome`。`reject` の `outcome` は `null`。

| `code` | `retryable` | 条件 | 復旧 |
|---|---|---|---|
| `GENIUS_CARD_NOT_FOUND` | 0 | カードが無い | 一覧を読み直す |
| `GENIUS_CARD_DISCARDED` | 0 | 破棄されたカード | 書かない |
| `GENIUS_ALREADY_DECIDED` | 0 | その案が、もう決まっている | 読み直す |

| 入力・状況 | 期待結果 |
|---|---|
| `confirm` | 結果が保存される |
| 決まった案をもう一度 | `GENIUS_ALREADY_DECIDED` |

## outcome.proposal.stats.read

| 項目 | 内容 |
|---|---|
| 目的 | 案がどれだけ認められたかを読む |
| 口 | サービス間 transport (番号は未割り当て)。今は `GET /api/clone/stats/outcome-proposals` |
| 版 | 1 |
| 認証と認可 | 一覧の「共通の決まり」 |
| 副作用 | なし |
| 使う相手 | `cli` |
| `waitMs` | 1000 |
| 同時に進める数 | 一覧の「共通の決まり」 |

要求: なし。

応答: 状態ごとの件数。

固有の拒否は無い。

| 入力・状況 | 期待結果 |
|---|---|
| 0 件 | 件数は 0 |

## seat.proposal.list

| 項目 | 内容 |
|---|---|
| 目的 | カードを席に分ける案を読む |
| 口 | サービス間 transport (番号は未割り当て)。今は `GET /api/clone/seat-proposals` |
| 版 | 1 |
| 認証と認可 | 一覧の「共通の決まり」 |
| 副作用 | なし |
| 使う相手 | `browser`、`cli` |
| `waitMs` | 1000 |
| 同時に進める数 | 一覧の「共通の決まり」 |

要求: [api.md](./api.md) の `/api/clone/seat-proposals` の行と同じ。

応答: `proposals, coverage`。

固有の拒否は無い。

| 入力・状況 | 期待結果 |
|---|---|
| `status=proposed` | 決めていない案だけ |

## seat.proposal.decide

| 項目 | 内容 |
|---|---|
| 目的 | 席の案を、認めるか断る |
| 口 | サービス間 transport (番号は未割り当て)。今は `POST /api/clone/seat-proposals/:id/decision` |
| 版 | 1 |
| 認証と認可 | 一覧の「共通の決まり」 |
| 副作用 | 案の状態と、カードの席を変える |
| 使う相手 | `browser`、`cli` |
| `waitMs` | 1000 |
| 同時に進める数 | 一覧の「共通の決まり」 |

要求: [api.md](./api.md) の `/api/clone/seat-proposals/:id/decision` の行と同じ。

応答: 決めた後の案。

| `code` | `retryable` | 条件 | 復旧 |
|---|---|---|---|
| `GENIUS_PROPOSAL_NOT_FOUND` | 0 | 案が無い | 一覧を読み直す |
| `GENIUS_CARD_DISCARDED` | 0 | 破棄されたカード | 書かない |
| `GENIUS_ALREADY_DECIDED` | 0 | その案が、もう決まっている | 読み直す |

| 入力・状況 | 期待結果 |
|---|---|
| `confirm` と別の `seat` | その席で決まる |
| 決まった案をもう一度 | `GENIUS_ALREADY_DECIDED` |

## seat.proposal.generate

### 基本

| 項目 | 内容 |
|---|---|
| 目的 | 席の無いカードをまとめて分類し、案を作る |
| 口 | サービス間 transport (番号は未割り当て)。今は `POST /api/clone/seat-proposals/generate` |
| 版 | 1。項目の追加は互換 |
| 認証と認可 | `browser` だけ |
| 副作用 | 席の案を保存する。席は決めない |
| 使う相手 | `browser` |
| `waitMs` | 1000 |
| `timeoutMs` | 3600000 (60 分)。1 枚の上限 5 分で 50 枚を 5 並列にすると 50 分。余りを足した |
| `retainMs` | 3600000 |
| `durable` | `true` |
| `cancel` | `cooperative`。今の束が終わった所で止める |
| 同時に進める数 | 1。動いている間は `CHAIN_BUSY` |

### 要求

`limit` (1〜50 の整数、任意)。

### チェーンの形

```text
seat.proposal.generate
├─ select                               席も案も無いカードを選ぶ
└─ cards × 束の数 (上限 5、並列) after select   カードを分類する
```

| 単位 | `after` | 必須 | 結果 | 失敗の理由 | 実行する所 | 目安の時間 |
|---|---|---|---|---|---|---|
| `select` | - | 必須 | `cards:整数` | `store-failed` (再試行可)。`none` | 自分 (DB) | 0.1 秒、上限 60 秒 |
| `cards`。`key` は束の番号 | `select` | 任意 | `proposed, failed:整数` | 1 枚ごとの失敗は `failed` に数える。全部失敗したら `generation-unavailable` (再試行可)。作った案は残る | 自分 (LLM か分類の模型) | 1 枚 10 秒、上限 1 枚 300 秒 |

深さは 2、最大 7。1 束は 10 枚まで。並列の数は、LLM を使うほかの仕事と合わせた上限に従う。途中の件数は確定している。

### 応答とエラー

`data` は `scanned, proposed, failed:整数`。

| `code` | `retryable` | 条件 | 復旧 |
|---|---|---|---|
| 共通の `code` | - | [README.md](./README.md#エラー) | 同じ |

### 受け入れケース

受付、読み直し、取消、期限は
[ステートフルプロセスチェーン](https://github.com/LUDIARS/AIFormat/blob/main/protocol/stateful-process-chain.md#状態と操作)に従う。

| 入力・状況 | 期待結果 |
|---|---|
| 対象が無い | 1 秒以内に `succeeded`。すべて 0 |
| 50 枚 | 1 秒で `pending`。束ごとに件数が push で届く |
| 1 枚で LLM が落ちる | `failed` が 1。根は `succeeded` |
| LLM が動いていない | 全部の束が `generation-unavailable`。根も同じ理由で `failed` にする。席の案は無い |

### 切り替え

| 項目 | 内容 |
|---|---|
| 今の口 | 200 で件数。50 枚を 1 枚ずつ順に分類し、終わるまで答えない (上限なし)。同時に 2 つまでで、超えると黙って待つ |
| 今の相手 | 画面。CLI の `seats propose` は、この口を呼ばずに同じ仕事を自分で行う |
| 変わること | 1 秒で答える。並列に進む。待たせずに `CHAIN_BUSY` を返す |
| 並べて動かす間 | 画面が移るまで |
