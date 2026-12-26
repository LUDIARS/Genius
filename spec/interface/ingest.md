---
type: interface
title: "取り込みの API"
description: "ソースから判断カードを作る取り込みの実行と、過去の実行の記録を読む API。"
service: genius
domain: ingest-pipeline
status: draft
related:
  - ./README.md
  - ./api.md
  - ../setup/ingest.md
  - ../feature/operations.md
updated: 2026-12-25
---

# 取り込みの API

共通の決まりは [README.md](./README.md)、ソースと Tier、失敗の隔離の規則は [operations.md](../feature/operations.md) を正とする。

## ingest.run

### 基本

| 項目 | 内容 |
|---|---|
| 目的 | 定期処理か人が、ソースの新しい文書からカードを作り、どこまで進んだかを受け取る |
| 口 | [サービス間の接続](./service-link.md)の `0x0703`。HTTP の口は `POST /api/clone/ingest/run` と `GET /api/clone/ingest/runs/:id` (今のまま) |
| 版 | 1。項目の追加は互換 |
| 認証と認可 | サービスの資格。人の操作は、画面の利用者か `cli` |
| 副作用 | カード、カーソル、失敗の記録、質問、outcome の案を保存する。LLM を呼び、Elegantia へ送る |
| 使う相手 | `concordia`。`browser` と `cli` は HTTP の口を使う |
| `waitMs` | 1000 |
| `timeoutMs` | 14400000 (4 時間)。文書の数に上限が無いので、期限の 10 分前 (期限が 20 分より短ければ、その半分が過ぎた時) に新しい文書を始めるのをやめ、読み終えた所までカーソルを進め、残りを `remaining` で返して終える。Genius を止めるときも同じ。ふだんの時間は計っていない |
| `retainMs` | 86400000。夜の実行を翌日に読むため |
| `durable` | `true` |
| `cancel` | `cooperative`。今の文書が終わった所で止める。作ったカードは残り、カーソルは進めない。後処理はしない |
| 同時に進める数 | ソースごとに 1。動いているソースを含む要求は `GENIUS_INGEST_BUSY` |

### 要求

項目と値域は、[api.md](./api.md) の `/api/clone/ingest/run` の行と同じ (`sources`、`tier2`、`budgetFiles`、`allowMissing`、`retryFailed`)。

### チェーンの形

```text
ingest.run
├─ source × ソースの数 (上限 7、並列は 2 まで)        一つのソース
│  ├─ list                                          新しい文書を数える
│  ├─ documents × 束の数 (上限 24) after list       文書の束を読み、カードにする
│  └─ cursor          after 最後の documents        読み終えた所までカーソルを進める
├─ elegantia          after 最後の source           Elegantia へ送る (任意)
├─ housekeeping       after 最後の source           古い記録を片付ける (任意)
├─ questions          after 最後の source           補完質問を作る (任意)
└─ outcome-proposals  after 最後の source           outcome の案を作る (任意)
```

| 単位 | `after` | 必須 | 結果 | 失敗の理由 | 実行する所 | 目安の時間 |
|---|---|---|---|---|---|---|
| `source`。`key` はソースの名前 | - (並列) | 任意 | `documents, cards, merged, skipped, failed, remaining:整数` | 子の失敗と同じ理由。`source-missing` (再試行不可。`allowMissing` で飛ばした。失敗には数えない) | 自分 | 子の合計 |
| `list` | - | 必須 | `documents:整数` | `source-unreachable`、`source-timeout` (再試行可)。`none` | 自分。`memoria` のソースは `memoria` | 1 秒、上限 120 秒 |
| `documents`。`key` は束の番号 | `list`、2 つ目からは前の `documents` | 必須 | `documents, cards, merged, skipped, failed:整数` | 文書ごとの失敗は `failed` に数え、`ingest_failures` に残す。単位は `failed` にしない。DB に書けないときだけ `store-failed` (再試行可) | 自分 (LLM と埋め込みを含む) | 1 文書 1〜5 分 |
| `cursor` | 最後の `documents` | 必須 | `advanced:真偽` | `store-failed` (再試行可)。次の実行で同じ文書を読み直すだけなので `none` | 自分 (DB) | 0.1 秒、上限 60 秒 |
| `elegantia` | 最後の `source` | 任意 | `sent, queued:整数` | `elegantia-unreachable` (再試行可)。outbox に残る | `elegantia` | 1 秒、上限 60 秒 |
| `questions` | 最後の `source` | 任意 | `created:整数, sent:整数` | `generation-unavailable`、`notice-failed` (再試行可)。`none` | 自分 (LLM) と `concordia` | 1 分、上限 600 秒 |
| `outcome-proposals` | 最後の `source` | 任意 | `proposed, asked:整数` | `generation-unavailable` (再試行可)。`none` | 自分 (LLM) | 1 分、上限 600 秒 |
| `housekeeping` | 最後の `source` | 任意 | `pruned, discarded:整数` | `store-failed` (再試行可)。`none` | 自分 (DB) | 0.5 秒、上限 60 秒 |

- 深さは 3。単位の数は最大 194 (根 1、ソース 7、その下が 7 × (1 + 24 + 1)、後処理 4)。束は 1 回分をソースごとに 24 以下へ分け、
  大きさは文書の数から決める。文書一件ずつは単位にしない。
- ソースは 2 つまで並べて進め、束は順に進める。`after` に書けるのは一つなので、後処理は「最後」のソースの後に始めたうえで、残りの終わりを自分で待つ。
- 後処理は上の順に一つずつ行う。設定で無効なものは、0 件で `succeeded` にする。`retryFailed` では `cursor` を作らない。
- 呼び出し元が単位の数を絞ったら、束の数を減らして収める。
- 一つのソースが失敗しても、ほかは続ける。ソースは `任意` なので、失敗があっても根は `succeeded` になり、`failed` と
  `sourceFailures` で分かる。全部のソースが失敗したら、根を `all-sources-failed` (再試行可) で
  `failed` にする。
- 後処理の失敗は、取り込みの成否に数えない (今と同じ。[active-questioning.md](../feature/active-questioning.md) §5)。
- 単位の `result` は件数だけとする。**文書の本文、カードの本文、パスは載せない** (sensitive な文が混じるため)。
- カードの保存は、出典 (`sourceRef`) が同じなら足さないので、束をやり直しても二重にならない。
- 束の途中で失敗したソースの `documents` は、`effect` を `unknown` にする。
- 途中の件数は確定している (保存した後に数える)。ただし、全体の成否には使わない。

### 応答とエラー

`data` は `documents, cards, merged, skipped, failed, remaining:整数`、
`sourceFailures:{source:Name, kind:Name}[]` (7 件まで)、`runId` (HTTP の口で読める実行の Id)。`pending` の間も、今までの件数を入れる。
`unresolvedFailures:整数` は、終わったときに入る (数えられなければ無い)。

今の `status` の 4 語との対応は次のとおり。`completed-with-errors` を失敗と読まない決まりは、そのまま残る。

| 今 | チェーン |
|---|---|
| `running` | 根が `running` |
| `completed` | 根が `succeeded`、`failed` が 0、`sourceFailures` が空 |
| `completed-with-errors` | 根が `succeeded`、`failed` が 1 以上か、`sourceFailures` がある |
| `failed` | 根が `failed` |

| `code` | `retryable` | 条件 | 復旧 |
|---|---|---|---|
| 共通の `code` | - | [README.md](./README.md#エラー) | 同じ |
| `GENIUS_INVALID_ARGUMENT` | 0 | 値域の外、`budgetFiles` の使い方の誤り | 要求を直す |
| `GENIUS_SOURCE_NOT_CONFIGURED` | 0 | ソースの設定が無く、`allowMissing` も無い | 設定するか、`allowMissing` を付ける |
| `GENIUS_INGEST_BUSY` | 1 | 同じソースの取り込みが動いている | 終わりを待って出し直す |

### 受け入れケース

受付、読み直し、取消、期限は
[ステートフルプロセスチェーン](https://github.com/LUDIARS/AIFormat/blob/main/protocol/stateful-process-chain.md#状態と操作)に従う。

| 入力・状況 | 期待結果 |
|---|---|
| 新しい文書が無い | 後処理まで 1 秒以内に終われば `succeeded` の応答一つ。すべて 0 |
| 100 文書 | 1 秒で `pending`。束が終わるたびに件数が push で届き、最後に終端が届く |
| 一つの文書で LLM が落ちる | その束の `failed` が 1。束と根は `succeeded`。`retryFailed` で読み直せる |
| `memoria` に届かない | `memoria` の `source` は `source-unreachable`。ほかのソースは続き、根は `succeeded`、`sourceFailures` に 1 件 |
| 質問づくりが失敗する | `questions` は `failed`、根は `succeeded` |
| 途中で Genius が再起動する | 保存したカードは残る。根は `interrupted` で `failed`。`running` のまま残らない。カーソルが進んでいないソースは、次の実行が同じ文書を読み直すが、カードは二重にならない |
| 4 時間で終わらない量 | `remaining` が 1 以上で `succeeded`。次の実行が続きを読む |

### 切り替え

| 項目 | 内容 |
|---|---|
| 今の口 | `POST …/ingest/run` は 202 で `{id, status}`。`GET …/runs/:id` を、`running` でなくなるまで繰り返し読む |
| 今の相手 | Concordia の定期処理 (Node 版の依頼文と `inquiry` の client)、CLI (`ingest`)、画面 |
| 変わること | 問い合わせの繰り返しが無くなる。途中の件数と、失敗したソースが分かる。この口で頼んだ取り込みは、終わりを Concordia へ別に知らせない |
| 並べて動かす間 | Concordia と CLI と画面が移るまで。呼び出しが 14 日間無いことを確かめ、K.M. の了承を得て消す |

## ingest.run.read

| 項目 | 内容 |
|---|---|
| 目的 | 終わって時間がたった実行の記録を読む |
| 口 | サービス間 transport (番号は未割り当て)。今は `GET /api/clone/ingest/runs/:id` |
| 版 | 1 |
| 認証と認可 | 一覧の「共通の決まり」 |
| 副作用 | なし |
| 使う相手 | `browser`、`cli` |
| `waitMs` | 1000 |
| 同時に進める数 | 一覧の「共通の決まり」 |

要求: `runId` (Id、必須)。

応答: [api.md](./api.md) の `/api/clone/ingest/runs/:id` の行と同じ。

| `code` | `retryable` | 条件 | 復旧 |
|---|---|---|---|
| `GENIUS_INGEST_RUN_NOT_FOUND` | 0 | 記録が無い | Id を確かめる |

| 入力・状況 | 期待結果 |
|---|---|
| 昨日の実行 | 保存した件数と状態を返す |
| 動いている実行 | `status` は `running`。続きは `ReadChain` で読む |
| 無い Id | `GENIUS_INGEST_RUN_NOT_FOUND` |
