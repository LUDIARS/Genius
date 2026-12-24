---
type: interface
title: "Genius の API の一覧"
description: "Genius が出すすべての API の一覧と、共通の決まり。"
service: genius
domain: http-api
status: draft
related:
  - ./api.md
  - ./card.md
  - ./ingest.md
  - ./judgment.md
  - ./question.md
  - ./service.md
updated: 2026-12-25
---

# Genius の API の一覧

書式は AIFormat の [FORMAT_API.md](https://github.com/LUDIARS/AIFormat/blob/main/FORMAT_API.md) に従う。対象は C++ 版 (`native/`) とし、
Node 版に新しい口は足さない。

- **定義は次の形、「今は」は動いている形**である。transport とチェーンはまだ実装していない。今の口は、使う相手が全部移ったことを
  確かめ、K.M. の了承を得た後に消す。
- 今の HTTP の要求と応答の細かい形、MCP、hook、設定ファイルは [api.md](./api.md) にある。同じ事を二度書かず、定義からそこを指す。
- 画面は HTTPS のまま使う。チェーンの封筒を画面へ運ぶ形は AIFormat で決まっていないので、画面には「運び方は未確定」と読む。

## 一覧

口は、`service.health.read` と `service.ready.read` (HTTP のまま) を除き、どれも「サービス間 transport (番号は未割り当て)」へ移す。
表には今の口を書く。

### 判断カード

| 名前 | 口 | 答え方 | `waitMs` / `timeoutMs` | 副作用 | 使う相手 |
|---|---|---|---|---|---|
| [`card.search`](./card.md#cardsearch) | `POST /api/clone/query` | 単発 | 1000 / - | あり (記録だけ) | `concordia`、`actio`、`hook`、`cli`、`mcp` |
| [`card.search.batch`](./card.md#cardsearchbatch) | `POST /api/clone/query-batch` | 単発 | 1000 / - | あり (記録だけ) | `cli` |
| [`card.list`](./card.md#cardlist) | `GET /api/clone/cards` | 単発 | 1000 / - | なし | `browser` |
| [`card.read`](./card.md#cardread) | `GET /api/clone/cards/:id` | 単発 | 1000 / - | なし | `browser` |
| [`card.history.read`](./card.md#cardhistoryread) | `GET /api/clone/cards/:id/supersede-chain` | 単発 | 1000 / - | なし | `browser` |
| [`card.create`](./card.md#cardcreate) | `POST /api/clone/cards` | チェーン | 1000 / 420000 | あり | `browser` |
| [`card.update`](./card.md#cardupdate) | `PATCH /api/clone/cards/:id` | チェーン | 1000 / 420000 | あり | `browser` |
| [`card.export`](./card.md#cardexport) | `GET /api/clone/export` | 単発 | 1000 / - | なし | 見つかっていない |
| [`category.list`](./card.md#categorylist) | `GET /api/clone/categories` | 単発 | 1000 / - | なし | `browser` |
| [`category.create`](./card.md#categorycreate) | `POST /api/clone/categories` | 単発 | 1000 / - | あり | `browser` |

### 取り込み

| 名前 | 口 | 答え方 | `waitMs` / `timeoutMs` | 副作用 | 使う相手 |
|---|---|---|---|---|---|
| [`ingest.run`](./ingest.md#ingestrun) | `POST /api/clone/ingest/run`、`GET /api/clone/ingest/runs/:id` | チェーン | 1000 / 14400000 | あり | `concordia`、`browser`、`cli` |
| [`ingest.run.read`](./ingest.md#ingestrunread) | `GET /api/clone/ingest/runs/:id` | 単発 | 1000 / - | なし | `browser`、`cli` |

### 評価、結果、席

| 名前 | 口 | 答え方 | `waitMs` / `timeoutMs` | 副作用 | 使う相手 |
|---|---|---|---|---|---|
| [`card.feedback.record`](./judgment.md#cardfeedbackrecord) | `POST /api/clone/cards/:id/feedback` | 単発 | 1000 / - | あり | `browser`、`cli`、`mcp` |
| [`card.feedback.read`](./judgment.md#cardfeedbackread) | `GET /api/clone/cards/:id/feedback` | 単発 | 1000 / - | なし | `browser` |
| [`card.outcome.record`](./judgment.md#cardoutcomerecord) | `PUT /api/clone/cards/:id/outcome` | 単発 | 1000 / - | あり | `browser`、`cli` |
| [`card.outcome.read`](./judgment.md#cardoutcomeread) | `GET /api/clone/cards/:id/outcome` | 単発 | 1000 / - | なし | `browser`、`cli` |
| [`outcome.stats.read`](./judgment.md#outcomestatsread) | `GET /api/clone/stats/outcome` | 単発 | 1000 / - | なし | `browser`、`cli` |
| [`outcome.proposal.list`](./judgment.md#outcomeproposallist) | `GET /api/clone/outcome-proposals` | 単発 | 1000 / - | なし | `cli` |
| [`outcome.proposal.decide`](./judgment.md#outcomeproposaldecide) | `POST /api/clone/outcome-proposals/:cardId/decision` | 単発 | 1000 / - | あり | `cli` |
| [`outcome.proposal.stats.read`](./judgment.md#outcomeproposalstatsread) | `GET /api/clone/stats/outcome-proposals` | 単発 | 1000 / - | なし | `cli` |
| [`seat.proposal.list`](./judgment.md#seatproposallist) | `GET /api/clone/seat-proposals` | 単発 | 1000 / - | なし | `browser`、`cli` |
| [`seat.proposal.generate`](./judgment.md#seatproposalgenerate) | `POST /api/clone/seat-proposals/generate` | チェーン | 1000 / 3600000 | あり | `browser` |
| [`seat.proposal.decide`](./judgment.md#seatproposaldecide) | `POST /api/clone/seat-proposals/:id/decision` | 単発 | 1000 / - | あり | `browser`、`cli` |

### 補完質問

| 名前 | 口 | 答え方 | `waitMs` / `timeoutMs` | 副作用 | 使う相手 |
|---|---|---|---|---|---|
| [`question.list`](./question.md#questionlist) | `GET /api/clone/questions` | 単発 | 1000 / - | なし | `browser` |
| [`question.read`](./question.md#questionread) | `GET /api/clone/questions/:id` | 単発 | 1000 / - | なし | `browser` |
| [`question.answer`](./question.md#questionanswer) | `POST /api/clone/questions/:id/answer` | チェーン | 1000 / 900000 | あり | `browser` |
| [`question.dismiss`](./question.md#questiondismiss) | `POST /api/clone/questions/:id/dismiss` | 単発 | 1000 / - | あり | `browser` |

### サービスの状態

| 名前 | 口 | 答え方 | `waitMs` / `timeoutMs` | 副作用 | 使う相手 |
|---|---|---|---|---|---|
| [`service.health.read`](./service.md#servicehealthread) | `GET /healthz`、`GET /api/health` | 単発 | 1000 / - | なし | `excubitor`、`concordia` |
| [`service.ready.read`](./service.md#servicereadyread) | `GET /readyz` | 単発 | 1000 / - | なし | `cli`、人 |
| [`service.stats.read`](./service.md#servicestatsread) | `GET /api/clone/stats` | 単発 | 1000 / - | なし | `memoria`、`browser`、`cli` |

### HTTP ではない口

| 口 | 内容 | 答え方 |
|---|---|---|
| CLI (`query`、`ingest`、`feedback`、`stats`、`seats` と `outcome` の一覧と決定) | サーバの上の API を呼ぶ。一覧は [api.md](./api.md) の「CLI」 | 呼ぶ API と同じ。`ingest` は `ingest.run` の終わりまで待って件数を出す |
| CLI (`serve`、`migrate`、`migrate-data`、`reembed`、`categorize`、`eval`、`seats propose`、`outcome propose`、`outcome followup`) | 自分で DB と模型を使う仕事 | `serve` は常駐、`migrate` は単発。ほかは チェーン (運び方は未確定)。束ごとの件数を単位にする |
| MCP (標準入出力) の `genius_query`、`genius_card_feedback` | `card.search`、`card.feedback.record` を、公開のカードだけに絞って呼ぶ | 単発 |
| `/ui/` | 棚卸しの画面。**Node 版だけにあり、C++ 版は出さない** | - |

### Genius から呼ぶ先

| 相手 | 今の口 | 期限 | 送り直し | これから |
|---|---|---|---|---|
| `concordia` | `POST /v1/chat` (取り込みの結果、質問) | 10 秒 | 無し | 取り込みの結果は `ingest.run` の push に置き換える。質問を人へ届ける口は、Concordia の定義に合わせる。今の Concordia の C++ 版は、この口に答えない |
| `concordia` | セッションの状態の照会 | 5 秒 | 次の取り込みで | Concordia の定義に合わせる |
| `memoria` | 文書の一覧と本文 | 30 秒 | 次の取り込みで | Memoria の定義に合わせる |
| `elegantia` | outbox からの送信 | `native/src/elegantia` | 次の取り込みで | `ingest.run` の `elegantia` の単位 |
| LLM (CLI か Ollama)、埋め込み (Ollama) | 子プロセス、HTTP | 300 秒、30 秒 | 単位の試行 | 単位の表の上限 |

## 共通の決まり

### 認証と認可

今は資格を求めない。loopback だけで待ち、`Origin` を確かめる ([api.md](./api.md) の「ブラウザ経由の防御」)。これからは、
サービスどうしは transport の相互認証とサービスごとの資格で確かめ、定義の「使う相手」だけを通す。方式は AIFormat の
[service-transport.md](https://github.com/LUDIARS/AIFormat/blob/main/protocol/service-transport.md) の「未確定」が決まるのを待つ。
sensitive なカードと質問は、`browser` と `cli`、`card.search` で明示した相手のほかには返さない。

### 大きさと数

| 対象 | 今 | これから |
|---|---|---|
| 要求の本文 | 512 KiB | 同じ |
| 応答 | 一覧と検索は件数の上限あり。書き出しは上限なし | 一つの `data` と `result` は 256 KiB まで |
| 同時に進める数 | 応答の糸が 16 本。回答と席の案づくりだけ、同時に 2 つまで (超えると待つ) | 単発は 64 本まで受け、超えたら `GENIUS_BUSY`。LLM を使う仕事は、カードの追加と訂正も含めて全体で数え、待たせずに `CHAIN_BUSY` を返す |

### エラー

今の口は、どの失敗も `{"error": "文章"}` で返す。これからは次の `code` で分ける。`error` に、カードと文書の本文、絶対パス、
LLM の出力を入れない。

| `code` | `retryable` | 条件 | 復旧 | 今 |
|---|---|---|---|---|
| `GENIUS_UNAUTHENTICATED` | 0 | 資格を確かめられない | 認証からやり直す | - |
| `GENIUS_FORBIDDEN` | 0 | 使う相手でない、または対象への権限が無い | 権限を確かめる | 403 |
| `GENIUS_INVALID_ARGUMENT` | 0 | 要求の表に合わない。知らない key を含む | 要求を直す | 400、413、415 |
| `GENIUS_BUSY` | 1 | 単発の同時の数を超えた、停止の途中 | 時間を置いて出し直す | 503 |
| `GENIUS_INTERNAL` | 1 | 保存先が使えないなど | 同じ要求を出し直す | 500 |
| `CHAIN_…` | - | [ステートフルプロセスチェーン](https://github.com/LUDIARS/AIFormat/blob/main/protocol/stateful-process-chain.md) | 同じ | - |
