---
type: interface
title: "補完質問の API"
description: "Genius が人に訊く質問の一覧、回答、却下の API。"
service: genius
domain: http-api
status: draft
related:
  - ./README.md
  - ./api.md
  - ../feature/active-questioning.md
updated: 2026-12-25
---

# 補完質問の API

質問の作り方と状態は [active-questioning.md](../feature/active-questioning.md)、項目の形は [api.md](./api.md) の「補完質問」を正とする。
**sensitive な文を含みうるので、`browser` と `cli` 以外には返さない。**

## question.list

| 項目 | 内容 |
|---|---|
| 目的 | 答えを待っている質問を読む |
| 口 | サービス間 transport (番号は未割り当て)。今は `GET /api/clone/questions` |
| 版 | 1 |
| 認証と認可 | `browser` と `cli` だけ |
| 副作用 | なし |
| 使う相手 | `browser` |
| `waitMs` | 1000 |
| 同時に進める数 | 一覧の「共通の決まり」 |

要求: `status`、`limit` (1〜200)、`offset`。どれも任意。

応答: `questions` (根拠と、保存済みの回答を含む)。

固有の拒否は無い。

| 入力・状況 | 期待結果 |
|---|---|
| `status` を省く | 破棄した物を除いて返す |

## question.read

| 項目 | 内容 |
|---|---|
| 目的 | 一つの質問を読む |
| 口 | サービス間 transport (番号は未割り当て)。今は `GET /api/clone/questions/:id` |
| 版 | 1 |
| 認証と認可 | `browser` と `cli` だけ |
| 副作用 | なし |
| 使う相手 | `browser` |
| `waitMs` | 1000 |
| 同時に進める数 | 一覧の「共通の決まり」 |

要求: `questionId` (必須)。

応答: 質問 1 件。

| `code` | `retryable` | 条件 | 復旧 |
|---|---|---|---|
| `GENIUS_QUESTION_NOT_FOUND` | 0 | 質問が無い | 一覧を読み直す |

| 入力・状況 | 期待結果 |
|---|---|
| 無い Id | `GENIUS_QUESTION_NOT_FOUND` |

## question.dismiss

| 項目 | 内容 |
|---|---|
| 目的 | 質問を却下する |
| 口 | サービス間 transport (番号は未割り当て)。今は `POST /api/clone/questions/:id/dismiss` |
| 版 | 1 |
| 認証と認可 | `browser` と `cli` だけ |
| 副作用 | 質問の状態を変える。同じ対象を訊かなくなる |
| 使う相手 | `browser` |
| `waitMs` | 1000 |
| 同時に進める数 | 一覧の「共通の決まり」 |

要求: `questionId` (必須)。

応答: 却下した後の質問。

| `code` | `retryable` | 条件 | 復旧 |
|---|---|---|---|
| `GENIUS_QUESTION_NOT_FOUND` | 0 | 質問が無い | 一覧を読み直す |
| `GENIUS_QUESTION_CLOSED` | 0 | もう答えたか、却下したか、破棄した | 読み直す |
| `GENIUS_ANSWER_PENDING` | 0 | 整形の終わっていない回答がある | 同じ回答を送り直して終わらせる |

| 入力・状況 | 期待結果 |
|---|---|
| `open` の質問 | `dismissed` になる |
| 回答の途中 | `GENIUS_ANSWER_PENDING` |

## question.answer

### 基本

| 項目 | 内容 |
|---|---|
| 目的 | 人が質問に答え、答えからカードができるのを見届ける |
| 口 | サービス間 transport (番号は未割り当て)。今は `POST /api/clone/questions/:id/answer` |
| 版 | 1。項目の追加は互換 |
| 認証と認可 | `browser` と `cli` だけ。Discord の返信は、Genius の中から同じ仕事を始める |
| 副作用 | 回答、カード、置き換え、質問の状態を保存する。LLM を呼ぶ |
| 使う相手 | `browser` |
| `waitMs` | 1000 |
| `timeoutMs` | 900000 (15 分)。整形と検査の LLM が 5 分ずつ、埋め込みと DB に余りを足した |
| `retainMs` | 86400000 |
| `durable` | `true` |
| `cancel` | `none`。答えは残すため |
| 同時に進める数 | 一つの質問に 1。全体は、LLM を使う仕事を合わせて 2。超えたら `CHAIN_BUSY` |

### 要求

| 項目 | 型 | 必須 | 値域 |
|---|---|---|---|
| `questionId` | Id | 必須 | `open` の質問 |
| `text` | 文字列 | 必須 | 今の検証と同じ長さ |
| `winnerCardId` | Id | 矛盾の質問だけ必須 | ペアのどちらか |

### チェーンの形

```text
question.answer
├─ record                    答えの原文を保存する
├─ shape     after record    カードの形に整える
├─ gate      after shape     公開してよい文か確かめる (質問が public のときだけ足す)
├─ card      after gate      埋め込みを作り、カードを保存する
└─ complete  after card      置き換えを張り、質問を answered にする
```

| 単位 | `after` | 必須 | 結果 | 失敗の理由 | 実行する所 | 目安の時間 |
|---|---|---|---|---|---|---|
| `record` | - | 必須 | `answerId:Id` | `store-failed` (再試行可)。`none` | 自分 (DB) | 0.1 秒、上限 60 秒 |
| `shape` | `record` | 必須 | なし。本文は `question.read` で読む | `generation-unavailable`、`invalid-reply` (再試行可)。原文は残る | 自分 (LLM) | 20 秒、上限 300 秒 |
| `gate` | `shape` | 必須 | `visibility:文字列, checked:真偽` | なし。確かめられなければ `sensitive` にして進む | 自分 (LLM) | 10 秒、上限 300 秒 |
| `card` | `gate` (足さないときは `shape`) | 必須 | `cardId:Id` | `embedding-unavailable`、`store-failed` (再試行可)。原文は残る | 自分 (Ollama と DB) | 0.5 秒、上限 90 秒 |
| `complete` | `card` | 必須 | `supersededCardId?:Id` | `changed-meanwhile` (再試行不可)、`store-failed` (再試行可)。カードは残る | 自分 (DB) | 0.1 秒、上限 60 秒 |

- 深さは 2、最大 6。
- `record` が終わった後は、どこで失敗しても答えは失わない。同じ `questionId` と `text` で出し直せば、同じ `answerId` で続きから進む
  (今と同じ。[api.md](./api.md) の「補完質問」)。
- `result` に答えとカードの本文を載せない。

### 応答とエラー

`data` は `questionId, answerId, cardId:Id` と `supersededCardId?:Id`。

| `code` | `retryable` | 条件 | 復旧 |
|---|---|---|---|
| 共通の `code` | - | [README.md](./README.md#エラー) | 同じ |
| `GENIUS_QUESTION_NOT_FOUND` | 0 | 質問が無い | 一覧を読み直す |
| `GENIUS_QUESTION_CLOSED` | 0 | もう答えたか、却下したか、破棄した | 読み直す |
| `GENIUS_WINNER_REQUIRED` | 0 | 矛盾の質問で `winnerCardId` が無いか、ペアに無い | 選び直す |
| `GENIUS_ANSWER_PENDING` | 0 | 別の答えの整形が終わっていない | 前の答えを送り直して終わらせる |

### 受け入れケース

受付、読み直し、取消、期限は
[ステートフルプロセスチェーン](https://github.com/LUDIARS/AIFormat/blob/main/protocol/stateful-process-chain.md#状態と操作)に従う。

| 入力・状況 | 期待結果 |
|---|---|
| LLM が速く終わる | 1 秒以内なら `succeeded` の応答一つ |
| 整形に 20 秒 | 1 秒で `pending`、`record` は `succeeded`。20 秒後に push で終わる |
| 整形が落ちる | `shape` は `failed`、残りは `skipped`、根は `failed`。質問は `open`、答えは残る。同じ答えで出し直せる |
| 画面を閉じる | 仕事は続く。開き直して `ReadChain` で読める |

### 切り替え

| 項目 | 内容 |
|---|---|
| 今の口 | 201 で質問。LLM を待ち終わるまで答えない (最長で 10 分を超える) |
| 今の相手 | 画面 |
| 変わること | 1 秒で「答えを受け取った」と分かる。画面を閉じても終わる |
| 並べて動かす間 | 画面が移るまで |
