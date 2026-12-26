---
type: interface
title: "判断カードの API"
description: "判断カードの検索、一覧、追加、訂正、公開の書き出しの API。"
service: genius
domain: cards-store
status: draft
related:
  - ./README.md
  - ./api.md
  - ../feature/clone-db.md
  - ../feature/operations.md
updated: 2026-12-26
---

# 判断カードの API

共通の決まりは [README.md](./README.md)、項目と値域の詳しい形は [api.md](./api.md) にある。ここには写さない。

## card.search

| 項目 | 内容 |
|---|---|
| 目的 | 今の状況に近い判断を探す |
| 口 | [サービス間の接続](./service-link.md) の `0x0701` (仮の番号)。今の `POST /api/clone/query` も残る |
| 版 | 1 |
| 認証と認可 | 一覧の「共通の決まり」 |
| 副作用 | 検索の記録を 1 行足す |
| 使う相手 | `concordia`、`actio`、`hook`、`cli`、`mcp`。後の 3 つは Genius 自身の道具で、`POST /api/clone/query` を使う |
| `waitMs` | 1000 |
| 同時に進める数 | 16。超えたら `GENIUS_BUSY` |

要求: [api.md](./api.md) の `/api/clone/query` の行と同じ。

応答: `cards` と `tookMs`。小数の項目の運び方は [service-link.md](./service-link.md#値の形)。

単発に置くのは、ふだんは DB と短い埋め込みだけで終わるため。今は埋め込みを 30 秒まで待つので、`waitMs` を大きく超えうる。計った遅い側 (p99) が 1 秒を超えるなら `チェーン` へ変える。

| `code` | `retryable` | 条件 | 復旧 |
|---|---|---|---|
| `GENIUS_EMBEDDING_UNAVAILABLE` | 1 | 埋め込みの模型 (Ollama) が答えない | 時間を置いて出し直す。呼び出し元は助言なしで続ける |

| 入力・状況 | 期待結果 |
|---|---|
| 模型が温まっている | 1 秒以内に返す |
| 模型を読み込み直している | 1 秒を超えうる。埋め込みを 5 秒で打ち切り、`GENIUS_EMBEDDING_UNAVAILABLE` を返す |
| 統制外の `categories` | `GENIUS_INVALID_ARGUMENT` |

## card.search.batch

| 項目 | 内容 |
|---|---|
| 目的 | 複数の状況を一度に探す |
| 口 | サービス間 transport (番号は未割り当て)。今は `POST /api/clone/query-batch` |
| 版 | 1 |
| 認証と認可 | 一覧の「共通の決まり」 |
| 副作用 | 検索の記録を足す |
| 使う相手 | `cli` (評価の道具) |
| `waitMs` | 1000 |
| 同時に進める数 | 2。超えたら `GENIUS_BUSY` |

要求: [api.md](./api.md) の `/api/clone/query-batch` の行と同じ。1〜50 件。

応答: `results`。

| `code` | `retryable` | 条件 | 復旧 |
|---|---|---|---|
| `GENIUS_EMBEDDING_UNAVAILABLE` | 1 | `card.search` と同じ | 同じ |

| 入力・状況 | 期待結果 |
|---|---|
| 50 件 | 埋め込みを 1 回にまとめて返す |
| 51 件 | `GENIUS_INVALID_ARGUMENT` |

## card.list

| 項目 | 内容 |
|---|---|
| 目的 | 棚卸しの画面が、カードを絞って読む |
| 口 | サービス間 transport (番号は未割り当て)。今は `GET /api/clone/cards` |
| 版 | 1 |
| 認証と認可 | 一覧の「共通の決まり」 |
| 副作用 | なし |
| 使う相手 | `browser` |
| `waitMs` | 1000 |
| 同時に進める数 | 一覧の「共通の決まり」 |

要求: [api.md](./api.md) の `/api/clone/cards` の行と同じ。

応答: `cards` (`feedback`、`outcome`、`seat` を含む)。

固有の拒否は無い。

| 入力・状況 | 期待結果 |
|---|---|
| `includeRetired` を省く | 活性のカードだけ |
| 統制外の並び順 | `GENIUS_INVALID_ARGUMENT` |

## card.read

| 項目 | 内容 |
|---|---|
| 目的 | 1 枚を読む |
| 口 | サービス間 transport (番号は未割り当て)。今は `GET /api/clone/cards/:id` |
| 版 | 1 |
| 認証と認可 | 一覧の「共通の決まり」 |
| 副作用 | なし |
| 使う相手 | `browser` |
| `waitMs` | 1000 |
| 同時に進める数 | 一覧の「共通の決まり」 |

要求: `cardId` (Id、必須)。

応答: カード 1 枚。

| `code` | `retryable` | 条件 | 復旧 |
|---|---|---|---|
| `GENIUS_CARD_NOT_FOUND` | 0 | カードが無い | 一覧を読み直す |

| 入力・状況 | 期待結果 |
|---|---|
| ある Id | 返す |
| 無い Id | `GENIUS_CARD_NOT_FOUND` |

## card.history.read

| 項目 | 内容 |
|---|---|
| 目的 | 置き換えの前後をたどる |
| 口 | サービス間 transport (番号は未割り当て)。今は `GET /api/clone/cards/:id/supersede-chain` |
| 版 | 1 |
| 認証と認可 | 一覧の「共通の決まり」 |
| 副作用 | なし |
| 使う相手 | `browser` |
| `waitMs` | 1000 |
| 同時に進める数 | 一覧の「共通の決まり」 |

要求: `cardId` (Id、必須)。

応答: `card, supersedes, supersededBy`。

| `code` | `retryable` | 条件 | 復旧 |
|---|---|---|---|
| `GENIUS_CARD_NOT_FOUND` | 0 | カードが無い | 一覧を読み直す |

| 入力・状況 | 期待結果 |
|---|---|
| 置き換えの無いカード | どちらも空の配列 |
| 無い Id | `GENIUS_CARD_NOT_FOUND` |

## card.create

### 基本

| 項目 | 内容 |
|---|---|
| 目的 | 人が、判断を 1 枚、手で足す |
| 口 | サービス間 transport (番号は未割り当て)。今は `POST /api/clone/cards` |
| 版 | 1。項目の追加は互換 |
| 認証と認可 | `browser` だけ |
| 副作用 | カードを 1 枚足す |
| 使う相手 | `browser` |
| `waitMs` | 1000 |
| `timeoutMs` | 420000。LLM、埋め込み、DB の上限の合計に余りを足した |
| `retainMs` | 3600000 |
| `durable` | `true` |
| `cancel` | `cooperative`。`save` の前まで |
| 同時に進める数 | LLM を使う仕事を全体で 2。超えたら `CHAIN_BUSY` |

### 要求

[api.md](./api.md) の `/api/clone/cards` の行と同じ。

### チェーンの形

```text
card.create
├─ gate                  公開してよい文か確かめる (`visibility` が `public` のときだけ足す)
├─ embed   after gate    埋め込みを作る
└─ save    after embed   保存する
```

| 単位 | `after` | 必須 | 結果 | 失敗の理由 | 実行する所 | 目安の時間 |
|---|---|---|---|---|---|---|
| `gate` | - | 必須 | `visibility:文字列, checked:真偽` | なし。確かめられなければ、`checked` を `false`、`visibility` を `sensitive` にして進む | 自分 (LLM) | 10 秒、上限 300 秒 |
| `embed` | `gate` (足さないときは -) | 必須 | なし。`dimension` は呼び出し元に要らない | `embedding-unavailable` (再試行可)。`none` | 自分 (Ollama) | 0.2 秒、上限 30 秒 |
| `save` | `embed` | 必須 | `cardId:Id, created:真偽` | `store-failed` (再試行可)、`changed-meanwhile` (再試行不可)。`none` | 自分 (DB) | 0.1 秒、上限 60 秒 |

- 深さは 2、最大 4。どの単位も、終わるまで何も残さない。
- 今は、`public` の検査で「sensitive」と出たときも、LLM が落ちて確かめられないときも、拒否せずに `sensitive` で保存する
  (`native/src/distill/public_card_gate.cpp`)。安全な側へ倒す決まりなので新しい形でも同じにし、`gate` の `result` と
  `data.visibility` で、変わったことを呼び出し元に示す。

### 応答とエラー

`data` は `cardId:Id, created:真偽, visibility:文字列`。同じ `sourceRef` のカードがもうあれば、足さずに `created` を `false` にする。

| `code` | `retryable` | 条件 | 復旧 |
|---|---|---|---|
| 共通の `code` | - | [README.md](./README.md#エラー) | 同じ |

### 受け入れケース

受付、読み直し、取消、期限は
[ステートフルプロセスチェーン](https://github.com/LUDIARS/AIFormat/blob/main/protocol/stateful-process-chain.md#状態と操作)に従う。

| 入力・状況 | 期待結果 |
|---|---|
| `sensitive` の 1 枚 | 1 秒以内に `succeeded` |
| `public` の 1 枚で LLM に 10 秒 | 1 秒で `pending`、10 秒後に push で `succeeded` |
| 検査の LLM が落ちる | `gate` は `checked` が `false`。カードは `sensitive` で保存し、根は `succeeded` |
| 埋め込みの模型が落ちる | `embed` は `embedding-unavailable`、`save` は `skipped`、根は `failed`。カードは無い |
| 応答の前に切れて、同じ `chain` で出し直す | 二枚にならない |

### 切り替え

| 項目 | 内容 |
|---|---|
| 今の口 | 201 でカード。LLM と埋め込みを待ってから答える (最長で数分)。同じ `sourceRef` があると、違う中身でも 201 で古いカードを返す |
| 今の相手 | 画面 |
| 変わること | 1 秒で受け付ける。`sourceRef` を付けない要求を送り直しても二枚にならない。足さなかったことが `created` で分かる |
| 並べて動かす間 | 画面が移るまで |

## card.update

### 基本

| 項目 | 内容 |
|---|---|
| 目的 | 人が、カードを直す、置き換える、退役させる |
| 口 | サービス間 transport (番号は未割り当て)。今は `PATCH /api/clone/cards/:id` |
| 版 | 1。項目の追加は互換 |
| 認証と認可 | `browser` だけ |
| 副作用 | カードと変更の記録を書き換える |
| 使う相手 | `browser` |
| `waitMs` | 1000 |
| `timeoutMs` | `card.create` と同じ |
| `retainMs` | 3600000 |
| `durable` | `true` |
| `cancel` | `cooperative`。`save` の前まで |
| 同時に進める数 | `card.create` と合わせて 2。超えたら `CHAIN_BUSY` |

### 要求

[api.md](./api.md) の `PATCH …/cards/:id` の行と同じ。

### チェーンの形

```text
card.update
├─ gate                  公開してよい文か確かめる (sensitive から public へ上げるときだけ足す)
├─ embed   after gate    埋め込みを作る (本文か分類が変わるときだけ足す)
└─ save    after embed   保存する
```

| 単位 | `after` | 必須 | 結果 | 失敗の理由 | 実行する所 | 目安の時間 |
|---|---|---|---|---|---|---|
| `gate` | - | 必須 | `visibility:文字列, checked:真偽` | `sensitive-content` (再試行不可)、`generation-unavailable` (再試行可)。`none` | 自分 (LLM) | 10 秒、上限 300 秒 |
| `embed` | `gate` (足さないときは -) | 必須 | なし。`dimension` は呼び出し元に要らない | `embedding-unavailable` (再試行可)。`none` | 自分 (Ollama) | 0.2 秒、上限 30 秒 |
| `save` | `embed` | 必須 | `cardId:Id, created:真偽` | `store-failed` (再試行可)、`changed-meanwhile` (再試行不可)。`none` | 自分 (DB) | 0.1 秒、上限 60 秒 |

深さは 2、最大 4。本文も公開範囲も変えない要求 (退役、置き換え) は `save` だけになり、1 秒以内に終わる。

### 応答とエラー

`data` は `cardId:Id, visibility:文字列, updatedAt:Time`。

| `code` | `retryable` | 条件 | 復旧 |
|---|---|---|---|
| 共通の `code` | - | [README.md](./README.md#エラー) | 同じ |
| `GENIUS_CARD_NOT_FOUND` | 0 | カードが無い | 一覧を読み直す |
| `GENIUS_CARD_DISCARDED` | 0 | 破棄されたカード | 直さない |

### 受け入れケース

受付、読み直し、取消、期限は
[ステートフルプロセスチェーン](https://github.com/LUDIARS/AIFormat/blob/main/protocol/stateful-process-chain.md#状態と操作)に従う。

| 入力・状況 | 期待結果 |
|---|---|
| 退役 | 1 秒以内に `succeeded` |
| `public` へ上げて LLM に 10 秒 | `pending` の後に push |
| 検査で sensitive と出た | `gate` は `sensitive-content`、根は `failed`。カードは `sensitive` のまま |
| 検査の間に、ほかの人が本文を直した | `save` は `changed-meanwhile`。検査していない文を公開しない |

### 切り替え

| 項目 | 内容 |
|---|---|
| 今の口 | 200 でカード。拒否は 409 |
| 今の相手 | 画面 |
| 変わること | 1 秒で受け付ける。拒否の理由を `error.kind` で分ける |
| 並べて動かす間 | 画面が移るまで |

## card.export

| 項目 | 内容 |
|---|---|
| 目的 | 公開してよいカードを書き出す |
| 口 | サービス間 transport (番号は未割り当て)。今は `GET /api/clone/export` |
| 版 | 1 |
| 認証と認可 | 一覧の「共通の決まり」 |
| 副作用 | なし |
| 使う相手 | 見つかっていない (外の作業用) |
| `waitMs` | 1000 |
| 同時に進める数 | 一覧の「共通の決まり」 |

要求: `visibility` (`public` だけ、必須)、`category` (任意)、`cursor` (任意)。

応答: `cards` (500 枚まで)、`next`。活性の公開カードだけで、`sourceRef` と評価のメモは入れない。

今は全件を一度に返し、知らない query の key を黙って捨てる。

固有の拒否は無い。

| 入力・状況 | 期待結果 |
|---|---|
| `visibility` が無い | `GENIUS_INVALID_ARGUMENT` |
| 2,000 枚 | 500 枚ずつ 4 回で読める |

## category.list

| 項目 | 内容 |
|---|---|
| 目的 | 分類の語を読む |
| 口 | サービス間 transport (番号は未割り当て)。今は `GET /api/clone/categories` |
| 版 | 1 |
| 認証と認可 | 一覧の「共通の決まり」 |
| 副作用 | なし |
| 使う相手 | `browser` |
| `waitMs` | 1000 |
| 同時に進める数 | 一覧の「共通の決まり」 |

要求: なし。

応答: `categories`。

固有の拒否は無い。

| 入力・状況 | 期待結果 |
|---|---|
| いつでも | 全部を返す |

## category.create

| 項目 | 内容 |
|---|---|
| 目的 | 分類の語を足す |
| 口 | サービス間 transport (番号は未割り当て)。今は `POST /api/clone/categories` |
| 版 | 1 |
| 認証と認可 | `browser` だけ |
| 副作用 | 語を 1 つ足す。消せない |
| 使う相手 | `browser` |
| `waitMs` | 1000 |
| 同時に進める数 | 一覧の「共通の決まり」 |

要求: `name`、`description` (文字列、必須)。

応答: 足した語。

| `code` | `retryable` | 条件 | 復旧 |
|---|---|---|---|
| `GENIUS_CATEGORY_EXISTS` | 0 | 同じ名前がある | 今ある語を使う |

| 入力・状況 | 期待結果 |
|---|---|
| 新しい名前 | 足す |
| 同じ名前 | `GENIUS_CATEGORY_EXISTS` |
