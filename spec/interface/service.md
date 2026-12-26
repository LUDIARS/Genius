---
type: interface
title: "サービスの状態の API"
description: "生存確認、準備の確認、件数の要約の API。"
service: genius
domain: http-api
status: draft
related:
  - ./README.md
  - ./api.md
  - ../feature/operations.md
updated: 2026-12-26
---

# サービスの状態の API

応答の形は [api.md](./api.md) の表と同じ。

## service.health.read

| 項目 | 内容 |
|---|---|
| 目的 | 生きているかと、動いている版を返す |
| 口 | HTTP `GET /api/health`、`GET /healthz` |
| 版 | 1 |
| 認証と認可 | なし |
| 副作用 | なし |
| 使う相手 | `excubitor`、`concordia` |
| `waitMs` | 1000 |
| 同時に進める数 | 一覧の「共通の決まり」 |

要求: なし。

応答: `/api/health` は `ok, service, version`、`/healthz` は `ok`。

依存を見ない。Excubitor のカタログは、今は `/healthz` を見ている。`/api/health` へ寄せる。生存確認は transport に載せない。

固有の拒否は無い。

| 入力・状況 | 期待結果 |
|---|---|
| Ollama と DB が止まっている | 200 で答える |
| 停止の途中 | 503 |

## service.ready.read

| 項目 | 内容 |
|---|---|
| 目的 | 依存も含めて、仕事を受けられるかを返す |
| 口 | HTTP `GET /readyz` |
| 版 | 1 |
| 認証と認可 | なし |
| 副作用 | なし |
| 使う相手 | `cli`、人 |
| `waitMs` | 1000 |
| 同時に進める数 | 一覧の「共通の決まり」 |

要求: なし。

応答: `ok, model, cards, ollama, buildStale`。

今は Ollama を最長 30 秒待つ。生存確認と違い、応答の糸を長くふさぐので、待つのは 3 秒までにする。

| `code` | `retryable` | 条件 | 復旧 |
|---|---|---|---|
| HTTP 503 | 1 | Ollama か DB が使えない | 依存を直す |

| 入力・状況 | 期待結果 |
|---|---|
| Ollama が答えない | 3 秒で 503 を返す |

## service.stats.read

| 項目 | 内容 |
|---|---|
| 目的 | カードと取り込みの件数を読む |
| 口 | [サービス間の接続](./service-link.md) の `0x0702` (仮の番号)。今の `GET /api/clone/stats` も残る |
| 版 | 1 |
| 認証と認可 | 一覧の「共通の決まり」 |
| 副作用 | なし |
| 使う相手 | `memoria`、`browser`、`cli` |
| `waitMs` | 1000 |
| 同時に進める数 | 一覧の「共通の決まり」 |

要求: なし。

応答: [api.md](./api.md) の `/api/clone/stats` の行と同じ。

Memoria は使用量の画面で読む (`native/server/src/llm_usage/inventory.cpp`)。

固有の拒否は無い。

| 入力・状況 | 期待結果 |
|---|---|
| カードが 0 枚 | どれも 0 |
