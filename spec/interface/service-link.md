---
type: interface
title: "サービス間の接続"
description: "ほかのサービスが Genius の API を直に呼ぶための接続。設定、相手の確かめ方、操作と error の番号。"
service: genius
domain: service-link
status: implemented
related:
  - ./README.md
  - ./card.md
  - ./ingest.md
  - ./service.md
updated: 2026-12-29
---

# サービス間の接続

ほかのサービスは、HTTP の口のほかに、AIFormat の [サービス間 transport](https://github.com/LUDIARS/AIFormat/blob/main/protocol/service-transport.md) で
Genius を呼べる。運ぶ部品は [Celeritas](https://github.com/LUDIARS/Celeritas) で、同じ PC では管 (名前付きパイプか AF_UNIX) を使う。版は wire v4 で、前の版の相手とはつながらない。C++ 版だけにあり、実装は `native/src/wire/`。

**設定しなければ開かない。** 開いても、今の HTTP の口の動きは変わらない。

## 設定

`genius serve` が、起動のときに環境変数から読む。`GENIUS_SERVICE_LINK=1` なのに足りないものや形の違うものがあれば、起動しない。

| 名前 | 必須 | 内容 |
|---|---|---|
| `GENIUS_SERVICE_LINK` | - | `1` で開く。`0` か無しなら閉じたまま |
| `GENIUS_SERVICE_LINK_KEY` | 必須 | Genius の Ed25519 の秘密鍵 (PEM。改行は `\n` でもよい)。機密 |
| `GENIUS_SERVICE_LINK_CERNERE_KEYS` | 必須 | Cernere の公開鍵の指紋 (SHA-256、小文字の hex 64 桁)。Cernere が起動の記録に出す。鍵を替える間だけ、`,` で 2 つ書ける |
| `GENIUS_SERVICE_LINK_CERNERE_URL` | 任意 | Cernere が別の PC にあるときの `wss://` の URL。同じ PC にあれば使わない |
| `GENIUS_CERNERE_CLIENT_ID`、`GENIUS_CERNERE_CLIENT_SECRET` | 必須 | Cernere に登録した Genius の資格。後のほうは機密 |

- 秘密鍵と client secret は、読んだら自分の環境から消し、子プロセスへ渡さない。
- 証明書は、起動のたびに秘密鍵から作る。相手は公開鍵の指紋だけを見る。Genius の指紋は、起動のときに `[service-link] open …` の行に出る。
- 受けるのは同じ PC からの接続だけ。
- 止めるときは、受けた要求に答え終えてから接続を閉じる。待つのは 1 秒まで。

## 相手の確かめ方

Cernere の [サービス間の接続の API](https://github.com/LUDIARS/Cernere/blob/main/spec/interface/service-link.md) に従う。相手の一覧は Cernere から受け取り、
変わるたびに、張ってある接続も見直す。

1. 接続の相手が示した鍵が、一覧にある。
2. 要求ごとに、資格の署名、期限、宛先、呼ぶ側、接続の鍵、登録の世代が合う。合わなければ `GENIUS_UNAUTHENTICATED`。
3. 呼んだサービスが、その操作の「使う相手」に入っている。入っていなければ `GENIUS_FORBIDDEN`。

利用者の証明 (`subjectAuth`) の付いた要求は、どの操作でも `GENIUS_UNAUTHENTICATED` で断る。Cernere につながらなくても Genius は起動し、つながるまで試し続ける。
一覧を一度も受け取っていない間は、Cernere のほかとはつながらない。

## 番号

契約の番号 `0x07` と、下の番号は、AIFormat の台帳へ登録するまでの仮の割り当てである。`contractVersion` は 1。

| `operation` | 名前 | 使う相手 |
|---|---|---|
| `0x0701` | [`card.search`](./card.md#cardsearch) | `concordia`、`actio` |
| `0x0702` | [`service.stats.read`](./service.md#servicestatsread) | `memoria` |
| `0x0703` | [`ingest.run`](./ingest.md#ingestrun) (チェーン) | `concordia` |

| `code` | 名前 | `retryable` |
|---|---|---|
| `0x0701` | `GENIUS_VERSION_UNSUPPORTED` | 0 |
| `0x0702` | `GENIUS_UNAUTHENTICATED` | 0 |
| `0x0703` | `GENIUS_FORBIDDEN` | 0 |
| `0x0704` | `GENIUS_INVALID_ARGUMENT` | 0 |
| `0x0705` | `GENIUS_BUSY` | 1 |
| `0x0706` | `GENIUS_INTERNAL` | 1。待っても変わらない失敗 (応答が 1 MiB を超えたなど) では 0 |
| `0x0707` | `GENIUS_EMBEDDING_UNAVAILABLE` | 1 |
| `0x0708` | `GENIUS_SOURCE_NOT_CONFIGURED` | 0 |
| `0x0709` | `GENIUS_INGEST_BUSY` | 1 |

使う相手が `browser`、`hook`、`cli`、`mcp` だけの操作は、この接続に載せない。HTTP の口を使う。

## チェーン

AIFormat の [ステートフルプロセスチェーン](https://github.com/LUDIARS/AIFormat/blob/main/protocol/stateful-process-chain.md) に従う。
続きの読み直しと取消は、その仕様の `ReadChain` と `CancelChain` で受ける。

- 記録は PostgreSQL の `service_chains` に置く。再起動の後も、同じ `chain` の要求には同じ答えを返し、二度は動かさない。
- 途中で Genius が落ちたチェーンは、次の起動で `interrupted` の `failed` になる。
- 保持の期限が過ぎた記録は消す。値には、カードと文書の本文、path を入れない。

## 値の形

要求と応答の項目は、HTTP の口と同じ名前と意味にする。transport は小数を運ばないので、次の項目だけは、名前を変えて整数で運ぶ。

| HTTP の口 | サービス間の接続 |
|---|---|
| `score`、`confidence` (0〜1 の小数) | `scorePpm`、`confidencePpm` (百万分率。0.75 なら `750000`) |
| `tookMs` (小数) | `tookMs` (四捨五入した整数) |
