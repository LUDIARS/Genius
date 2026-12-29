# Genius C++ 移行 調査と計画 (job cpp-node-20261030)

作成 2026-12-13。基点 `main` e75ae4c。調査ブランチ `claude/funny-euler-u1e0th`。

Node + TypeScript のサービス (`src/`) を C++ の実行ファイル (`native/`) に移すための調査結果と計画。
移行の実装は後述の段 (7 章) ごとに進める。W0 (骨組み) は済んだ (`native/README.md`)。

目的は LUDIARS の他の移行と同じく **脆弱性の受け口を減らすこと** と **余分な依存を増やさないこと**
(常駐サービスごとの V8 のメモリも減る)。速度は目的にしない。

- 変えないもの: HTTP の経路・JSON の形・port 4230 (`genius.config.json` loader 経由)・`/healthz` `/readyz`・
  loopback bind の既定・DB ファイル (`data/` の SQLite + sqlite-vec) とスキーマ・設定キー・CLI のサブコマンドと出力。
- 画面 (`ui/`、棚卸し WebUI) は **移行しない・配信もしない**。使われていなかったので不要 (2026-12-13 の方針)。
  `/ui/` の経路と Excubitor の viewer 入口 (`excubitor.catalog.yaml` の `viewer`) は切り替え (W6) で外し、
  `ui/` は Node 版の撤去 (W7) で消す。

## 決まったこと (2026-12-13)

| 項目 | 決定 |
|---|---|
| 土台 | **Portus (`cpp/`) と Lorica を、サービスで必要に応じて使う。** HTTP サーバ / ルータ・HTTP(S) クライアント・ログ・JSON は Portus。入力の課金とハードニングは Lorica |
| UI | 移行しない (上記)。それ以外の移行はそのまま続ける |
| Lapilli `native/` | 使わない。Boost と nlohmann_json を持ち込み、Portus の JSON・HTTP と二重になるため。SQLite のラッパーは Lapilli `cpp/sqlite` (C++17・依存なし) を使う |
| Lorica の commit | `5e8281b` (Manus / Discutere と同じ、job cpp-lorica-20261111)。configure で照合する |
| 言語の版 | C++23 (Portus が要る) |
| sqlite-vec | amalgamation をハッシュ固定で取得して静的リンク (W0 で実装・検証済み) |
| 意図した差 (4.6) | 表のとおり全部受け入れる (2026-12-14) |
| DB | **PostgreSQL に移す** (2026-12-14)。sqlite-vec は使わない方向。設計は 8 の 1 |
| PostgreSQL の置き場所 | どこでもよい。MELPOT のものは MELPOT PC に置く (2026-12-14) |
| 追加のライブラリ | libpq・pgvector などは入れてよい (2026-12-14) |
| 蒸留の LLM の認証 | 個人で蒸留するならサブスク (claude CLI のログイン) でよい (2026-12-14)。Nexus PR #1 は main に入った (`5b3074e`) |
| outcome の確かめ方 | 行動ログ (Memoria のライフログ) を元にする (2026-12-14)。設計は `spec/feature/outcome-lifelog.md` |
| 行動ログの読む範囲 | 読める行動ログは全部読む (位置・訪問・食事・Discord の動き・ブラウジング・アプリ・傾向も)。カードの domain を問わない。処理はローカルだけ (2026-12-14) |
| 行動ログの outcome の実装先・確定の入口・既定値 | C++ 版だけ (PostgreSQL の W4c の時点で次の版、W4b の後)。Node 版には作らず W7 で撤去。確定は Discord に限らない API (`/api/clone/outcome-proposals`) で、外へ転送してよいのは種類・件数・期間と verdict・確からしさだけ。既定値は 14 日・上位 30 件・類似度 0.35・下限なし (2026-12-15) |
| Node 版の撤去の時期 | C++ 版が動いた (W6 の切り替えで本番が C++ になり、起動スモークと 1 日分の ingest が通った) 後に W7 で消す。それまで Node 版には機能を足さない (2026-12-15) |
| Memoria の notes | Tabula が local モードのときだけ読み、それ以外は警告して飛ばす (2026-12-14、8 の 9) |
| catalog の port の先頭 0 | ConfigError で断る (2026-12-14)。YAML 1.1 は 8 進数として読むため。Node 版と C++ 版の両方 |
| Augur のランタイムの std::regex | Augur へ置き換えの PR を出す (2026-12-14)。入ったら Genius の `-Wno-error=maybe-uninitialized` を外す |
| LLM の呼び出し | **Nexus とつなぐ** (2026-12-14)。claude CLI の解決 (実行ファイルの探し方・`native_only` / `allow_node_entry`)・モデルの役割名の解決は Nexus (`Nexus::one_shot`) に任せる。Lapilli `native/` の one_shot は Nexus へ移ったので、Nexus の PR が main に入ったら付け替える |
| harness hook | Node のまま残す (2026-12-14) |
| Windows の確認 | 本人が後で実機で行う (2026-12-14) |
| Portus の commit | `0c68522` (Portus PR #6 で Linux のビルドが直った main、2026-12-14) |
| Augur の契約 | **C++ に付け替える** (2026-12-14)。`native/` を別の Augur project にする (8 の 5) |

---

## 0. 調査で参照したリポジトリ

| リポ | 見たもの | 分かったこと |
|---|---|---|
| LUDIARS/Lapilli | `native/` (`spec/feature/native-common.md`)、`cpp/sqlite` | C++ 移植サービス共通の基盤がある。`Lapilli::core` (JS 互換 JSON・UTF-16 文字列・子プロセス・行分割・境界付きファイル I/O・parseArgs・URL)、`Lapilli::net` (Beast の HTTP サーバ / クライアント、SSRF 方針)、`Lapilli::one_shot` (`@ludiars/one-shot` の C++ 版。役割名 → モデル解決を含む)、`Lapilli::crypto`。調査時点では土台の候補だったが、Boost / nlohmann を持ち込むため使わないことにした (「決まったこと」)。`cpp/sqlite` だけ使う。解決の規則 (one_shot の Windows の扱いなど) は移植の参考にする |
| LUDIARS/Manus | `spec/plan/cpp-port.md`、`native/CMakeLists.txt` | 移行計画書の型 (依存の棚卸し・機能の対応表・安全の対応表・意図的な差・テストの対応表・golden・ビルド)。この文書はこの型に揃えた |
| LUDIARS/Discutere | `native/docs/PORTING.md` `INVENTORY.md` `native/cmake/DiDependencies.cmake` | better-sqlite3 → **better-sqlite3 の npm tarball 同梱の SQLite amalgamation をハッシュ固定で取得して静的リンク** (移行前と同じ実体・同じコンパイル定義)。hono → 自前の小さなルータ、zod → 手書きの検証。TS → C++ の名前の規則 |
| LUDIARS/Ingenium | `native/docs/porting.md` | 関数単位の忠実移植の規約、Lapilli への薄い転送層 (`ig::*`)、ClaudeCliLlm の C++ 版 |
| LUDIARS/Portus | `cpp/` | C++23 のサーバ基盤 (表駆動ルータ・HTTP サーバ・HTTP(S) クライアント・ログ・JSON・`.env`・UUID)。依存は OpenSSL と Lorica だけ。書き方の手本 (タブ・なぜを書く日本語の `//`・1 ファイル 1 責務) |
| LUDIARS/Lorica | — | 入力の課金 (`input_budget`・`checked_*`)・`lorica_harden_target`・`lorica_deprecate_unsafe_apis` |
| LUDIARS/LUDIARS | `PROJECT-CODES.md` ほか | 移行済み: Ingenium / Odeum / Curare / Discutere / Manus / Tirocinium。Excubitor には native の runtime が無いため、catalog は `runtime: node` のまま `command` に実行ファイルを書く慣行 |

---

## 1. 規模

| | ファイル | 行 |
|---|---|---|
| `src/` (TS) | 189 | 18,565 |
| `test/` (vitest) | 58 ファイル / 426 ケース | 11,837 |
| `ui/` (移行しない・不要) | 21 | (hooks・mcp と合わせ約 2,100) |
| `hooks/*.mjs` (harness hook) | 3 | 後述 (人間の判断) |

モジュール別 (`src/<dir>`、行数):

| モジュール | 行 | 移植先 |
|---|---|---|
| questions | 2,396 | `native/src/questions/` |
| readers | 2,144 | `native/src/readers/` |
| ingest | 1,757 | `native/src/ingest/` |
| api (routes / middleware / ui) | 1,185 | `native/src/api/` |
| distill | 1,040 | `native/src/distill/` |
| cards | 972 | `native/src/cards/` |
| db (migrations 13 本) | 956 | `native/src/db/` |
| config | 909 | `native/src/config/` |
| outcome | 695 | `native/src/outcome/` |
| embedding | 665 | `native/src/embedding/` |
| services | 661 | `native/src/services/` |
| elegantia | 524 | `native/src/elegantia/` |
| runtime | 505 | `native/src/runtime/` |
| client | 489 | `native/src/client/` |
| seats / domain / classify / feedback / query / commands | 約 2,100 | 同名 |
| contracts (Augur の契約) | 234 | 7 章 (Augur) 参照 |
| mcp | 154 | `native/src/mcp/` |
| その他 (stats, eval, sessions, categories, cli.ts, server.ts, contract-runtime.ts) | 約 1,150 | 同名・`main.cpp` |

Discutere (55,520 行) の 1/3、Manus (Node 部分) よりは大きい。

---

## 2. 依存の棚卸し

### 2.1 移行前 (実行時)

| 依存 | 版 | 用途 | 移行後 | 理由 |
|---|---|---|---|---|
| Node.js ランタイム (V8・libuv・llhttp・OpenSSL・undici ほか同梱) | >= 22 | 実行環境 | **不要になる** (サーバ・CLI・MCP) | |
| `hono` + `@hono/node-server` + `hono/body-limit` | 4.13.12 / 2.0.10 | HTTP (29 経路) | 置き換え → Portus の `HttpServer` (表駆動ルータ・ミドルウェア・ボディ上限) | 本文上限 512 KiB は Portus のボディ上限で。`allowed_hosts` で DNS リバインディングも防ぐ |
| `better-sqlite3` | 13.0.3 (SQLite 3.53.4) | DB | 置き換え → SQLite amalgamation を静的リンク | Discutere と同じく better-sqlite3 13.0.3 の tarball から取り出す (移行前と同じ実体)。Windows にはシステムの SQLite が無いので取得物を使う。ラッパーは Lapilli `cpp/sqlite` (find_package(SQLite3) をこの静的ライブラリに向けて使う) |
| `sqlite-vec` | 0.1.9 | `vec0` 仮想テーブル (KNN)・`vec_distance_cosine` | 置き換え → sqlite-vec の **amalgamation (`sqlite-vec.c` 1 ファイル) を静的リンク** し `sqlite3_auto_extension` で登録 | 4 章で検証済み。**共通の許可表に無い新しい依存** (8 章) |
| `@ludiars/one-shot` (`lib/lapilli` submodule) | — | Claude のモデル役割名の解決 | 置き換え → `native/src/distill/` に移植 (Concordia の role map を読む `resolveModel` だけ) | Lapilli `native/` の `one_shot` は Boost / nlohmann を持ち込むので使わない |
| `@modelcontextprotocol/sdk` | 1.29.0 | MCP stdio サーバ (`genius_query` / feedback の 2 ツール) | 置き換え → 手書きの JSON-RPC 2.0 over stdio (1 行 1 メッセージ、Portus の JSON) | 使うのは `initialize` / `tools/list` / `tools/call` / `ping` と通知だけ。前例なし (8 章) |
| `@typesafe-ai/sdk` | 0.6.0 (推移的依存 0、dist 693 行) | Jev 判定 (公開安全な象限だけ) | 置き換え → `POST /v1/systemone` を `portus::fetch` (TLS・証明書検証・リダイレクト禁止) で直接叩く | Genius で唯一マシン外へ出る経路。`disclosure === "public"` 以外を落とす二重チェックを同じ挙動で移す |
| `zod` | 4.4.3 | 入力検証 (37 箇所) | 置き換え → 手書きの検証関数 | Manus・Discutere と同じ。受理条件を zod と同じにし、境界テストで確かめる |
| `ulid` | 3.0.2 | ID 生成 | 置き換え → 自前 (OpenSSL の `RAND_bytes` + Crockford base32) | 30 行程度。単調性の要否を確認する |

Node 組み込み: `node:child_process` (claude CLI の起動 → 自前の `gn::process`: argv のみ・期限・出力上限・プロセスツリーごと kill)、
`fs` / `readline` / `stream` (リーダの境界付き読み込み → 自前、Lorica で課金。Portus の `file_follow` が使えるか W2 で見る)、
`crypto` (→ Portus `crypto.hpp` / OpenSSL)、`perf_hooks`、`util.parseArgs` (→ 自前の小さな解析)、
`fetch` 7 箇所 (Ollama・Concordia ×3・Elegantia・Jev・Genius 自身 → `portus::fetch`)。

### 2.2 移行後 (C++)

| 依存 | 版・取得 | 用途 |
|---|---|---|
| C++20 標準ライブラリ / OS API | — | |
| Portus `cpp/` | submodule `lib/portus`、`3265997` | HTTP サーバ / ルータ・HTTP(S) クライアント・ログ・JSON |
| Lapilli `cpp/sqlite` | submodule `lib/lapilli` (既存) | SQLite の薄いラッパー |
| Lapilli `native/` (core・one_shot) | submodule `lib/lapilli` (W3a から) | 子プロセスの起動 (`lapilli::process`、シェルなし・時間切れ・出力の上限・プロセス木ごと止める)・`claude -p` のモデルの役割名の解決 (`lapilli::one_shot::resolve_model`)。crypto と net は作らない |
| nlohmann_json 3.11.3 | Lapilli `native/` がハッシュ固定で取る (許可表の依存) | Lapilli `native/` の内部 |
| OpenSSL 3 | システム (`find_package`) | TLS (Jev)、乱数、SHA-256 |
| Lorica | submodule `lib/lorica`、`bf6e494` | 入力の課金・ハードニング・契約の実行時 |
| Celeritas | submodule `lib/celeritas`、`5d12535` | サービスどうしの通信。同じ PC は管 (名前付きパイプか AF_UNIX) ([service-link.md](../interface/service-link.md)) |
| SQLite 3.53.4 amalgamation | `better-sqlite3-13.0.3.tgz` SHA256 `77e0513d…68cb` (Discutere と同一物) | DB |
| libpq (PostgreSQL 16 のクライアント) | システム (`find_package(PostgreSQL)`、Debian/Ubuntu は `libpq-dev`) | `gn::pg` (portus::DbPool の実装) |
| pgvector 0.6 以上 | PostgreSQL のサーバ側の拡張 (`CREATE EXTENSION vector`) | `clone_vec` の `vector(1024)` |
| **sqlite-vec 0.1.9 amalgamation** | GitHub release `sqlite-vec-0.1.9-amalgamation.tar.gz` SHA256 `3acd67cb4aff080c7050926fd3cf8227905fe5b7ee3829d8ee5024ab1283cf61` | `vec0` / `vec_distance_cosine` |

npm の実行時依存は 0 になる。残る npm 依存は hook (8 章の判断次第) と golden 記録用の開発時依存だけ。

---

## 3. 機能の対応表 (主要部)

名前の規則は Discutere / Ingenium と同じ: `src/a/b-c.ts` → `native/src/a/b_c.{hpp,cpp}`、名前空間 `gn::a`、
関数は snake_case、型は PascalCase、JSON に出る欄は TS のプロパティ名 (camelCase) のまま、キー順は TS のリテラル順。

| 元 (TS) | C++ | 備考 |
|---|---|---|
| `server.ts` / `runtime/*` | `native/src/main.cpp`, `native/src/runtime/` | 起動・配線・シグナル・終了処理 (`shutdown-resources`)・build 鮮度 (`build-freshness` は C++ のビルド ID で判定し直す) |
| `cli.ts` / `commands/*` / `eval/cli.ts` / `db/migrate-cli.ts` | `native/src/cli/` | 1 つの実行ファイル `genius` のサブコマンド (`serve` / `ingest` / `query` / `migrate` / `eval` / `mcp` / seat・outcome 系)。引数の解析は自前 (parseArgs の strict と同じ受理条件) |
| `config/*` | `native/src/config/` | `genius.config.json` の strict 検証・port 4230・allowed origins 完全一致・Elegantia / source 解決。外部 embedding URL の拒否を同じ挙動で |
| `api/app.ts` + `routes/*` (29 経路) + `middleware/*` | `native/src/api/` | origin guard (完全一致)・JSON Content-Type guard・本文 512 KiB・バッチ 50 件・カテゴリー 32 件などの上限 |
| `api/ui/*` `api/routes/ui.ts` | 移行しない | UI は不要。C++ 版に `/ui/` は無い (404) |
| `db/*` (migrations 001〜013) | `native/src/db/` | 同じ DDL を同じ順で。`schema_migrations` の互換を保ち、Node 版が作った DB をそのまま開く |
| `cards/*` `categories/*` `feedback/*` `outcome/*` `seats/*` `stats/*` `questions/*-repository.ts` | 同名 | 生 SQL は TS のものをそのまま (bind のみ) |
| `embedding/*` | `native/src/embedding/` | Ollama `/api/embed` (loopback)、`vec0` の KNN、vector codec (float32 LE)、cache、reembed |
| `distill/*` | `native/src/distill/` | claude-cli (`--tools ""`・`--no-session-persistence`・`--strict-mcp-config` 等の無効化を同じ引数で)・ollama backend・JSON completion の解釈・public card gate・category vocabulary。backend 不備は fail-fast |
| `classify/*` | `native/src/classify/` | text-llm / Jev / disclosure routing |
| `readers/*` (9 種) | `native/src/readers/` | 読み取り専用・増分カーソル・I/O タイムアウト (`2026-09-01` の対策) を同じ挙動で。JSONL は 1 行ずつ上限付きで読む |
| `ingest/*` | `native/src/ingest/` | 非同期 run → worker スレッド + `std::atomic<bool>` キャンセル。失敗の隔離・`completed-with-errors`・Concordia 通知・JSONL ログ (タイムアウト付き追記) |
| `questions/*` `sessions/*` `outcome/*relay*` | 同名 | Concordia チャンネル経由の質問配信・14 日後の follow-up |
| `elegantia/*` | `native/src/elegantia/` | outbox と再送 |
| `query/*` `services/*` | 同名 | query batch (1 回の Ollama 往復)・query log |
| `client/*` (Genius 自身への HTTP クライアント) | `native/src/client/` | CLI と MCP が使う。接続先は loopback のみ |
| `mcp/*` | `native/src/mcp/` | `genius mcp` サブコマンド。public 固定・安全 DTO・「UNTRUSTED REFERENCE DATA」注記・汎用エラー文言を同じに |
| `contract-runtime.ts` / `contracts/*` | 8 章 | Augur の契約の扱いは人間の判断 |
| `ui/*` | 移行しない | W7 で消す |
| `hooks/*.mjs` | 8 章 | |

---

## 4. 難所と検証結果

### 4.1 sqlite-vec (検証済み)

このセッションで次を確かめた (コードはコミットしていない。再現手順をここに残す):

1. sqlite-vec 0.1.9 の amalgamation (`sqlite-vec.c` 10,199 行 + `sqlite-vec.h`) は GitHub release から取得でき、
   SHA256 は上表のとおり。
2. `gcc -c -DSQLITE_CORE sqlite-vec.c` で静的にコンパイルし、`sqlite3_auto_extension(sqlite3_vec_init)` で登録すると、
   Genius と同じ形の `CREATE VIRTUAL TABLE … USING vec0(card_id TEXT PRIMARY KEY, embedding float[N] distance_metric=cosine)`・
   `WHERE embedding MATCH ? AND k = ?` の KNN・`vec_distance_cosine` が C++ から動く。
3. **Node 版 (better-sqlite3 13.0.3 / SQLite 3.53.4 + npm sqlite-vec 0.1.9) が書いた DB ファイルを、C++ 側
   (静的リンクの sqlite-vec) でそのまま開き、同じ KNN 結果と距離を得た。** → 既存の `data/` の DB は移行作業なしで引き継げる。

残り: amalgamation の SQLite (3.53.4) と一緒にビルドしたときの確認、MSVC でのビルド (sqlite-vec は SIMD を任意で使う。
既定の定義で通るか)、`vec0` の入力 (bind する BLOB の大きさ) に Lorica の課金を入れる。

### 4.2 MCP stdio サーバ (前例なし)

C++ の MCP SDK は使わない (依存を増やさない)。stdio の MCP は 1 行 1 JSON-RPC メッセージなので、
上限付きの行読み + Portus の JSON で手書きする。実装する面は `initialize` (protocolVersion の交渉)・
`notifications/initialized`・`tools/list` (inputSchema / outputSchema は zod から生成していた JSON Schema を
**固定の JSON として持つ**)・`tools/call` (`structuredContent` と `content` の両方)・`ping`。
golden として Node 版の `tools/list` 応答と `tools/call` の応答を記録して比較する。1 行の上限・要素数・深さを Lorica で課金。

### 4.3 TypeSafe AI (Jev)

SDK は推移的依存 0・dist 693 行で、Genius が使うのは `systemOne` (`POST /v1/systemone`) の noul / choice だけ。
API キーは今と同じく設定か `TYPESAFE_API_KEY`。TLS は `portus::fetch` (証明書検証あり。Windows の ROOT ストアの扱いは W3 で確かめる)。
本物の API にはテストで繋がず、ローカルの偽サーバで要求・応答の形を確かめる。

### 4.4 非同期処理

TS の `async` は同期関数 + スレッドにする (Discutere の規約)。HTTP ハンドラから ingest run を始める箇所は
background executor に渡して即応答 (今の「非同期 run + `GET /runs/:id`」と同じ外形)。
SQLite は 1 接続 1 スレッド (Lapilli `cpp/sqlite` と同じ制約) なので、worker ごとに接続を開くか、DB スレッドに直列化する。
`setTimeout` を使うタイムアウト 4 箇所 (claude CLI ×2・ingest・JSONL ロガー) は `gn::process` の期限と
`std::condition_variable::wait_for` に置き換える。

### 4.5 Windows

本番の host は Windows (catalog の `cmd.exe` の注記)。クラウドでは Linux (GCC / Clang) でしかビルド・テストできない。
Manus の `honsha-check.ps1` と同じく、本社で MSVC の警告ゼロビルド・ctest・起動スモーク (`/healthz` `/readyz`) を行う手順を用意する。
`claude` CLI の実行ファイルをどう探すか (ネイティブだけか、npm 版の JS 入口も許すか) を決める (8 章)。

### 4.6 意図した差 (実装済みの段の分)

Node 版と挙動を変えたところ。入力の扱いは「Node 版が受けるものを C++ 版が断る」向きだけで、受けたものの結果は同じ。残りは文面・綴りの差。

| 段 | 場所 | Node 版 | C++ 版 | 理由 |
|---|---|---|---|---|
| W1b | 設定の URL 検査 (`embedding.baseUrl`・`sources.memoriaBaseUrl`・`notify.concordiaBaseUrl`・`server.allowedOrigins`) | WHATWG URL が `127.1`・`0x7f.0.0.1`・`2130706433`・`127.0.0.1.`・非圧縮の IPv6・`\`・`/../` `/%2e`・空の `?` `#`・空の userinfo・`http:127.0.0.1`・`http:///…`・IDN を書き換えて受ける | 普通の形 (`scheme://host[:port][/path]`、ASCII) だけを受け、それ以外は「plain absolute URL でない」の ConfigError | WHATWG の書き換えを全部まねると検査の正しさが追えない。設定に普通に書く値は同じに受ける。`gn.config.url_compat` が「C++ が受けたものは Node と同じ正規化」「Node が断ったものは C++ も断る」を確かめる |
| W1b | 文字列の長さの上限 (`questions.deciderDiscordUserId` の 64 文字) | UTF-16 の符号単位で数える | バイトで数える | Discord の user id は ASCII の数字だけなので同じ。非 ASCII の値は C++ 版の方が早く上限に当たる |
| W1b | 設定のエラー文 | zod の `prettifyError` の文面 | 同じ形 (`✖ … → at <path>`) だが文言は同一ではない | 文言を比べるテストは TS にも無い (どれも `Invalid config` と項目名だけを見る) |
| W1b | `genius migrate` の出力 | `JSON.stringify` | Portus の `Json::dump` | パスに制御文字 (0x7F・\b・\f) を含むときだけ escape の綴りが違う (どちらも正しい JSON) |
| W1c | カードの入力検証のエラー文 (`ValidationError`) | zod の `ZodError` (問題を全部並べる) | 最初の問題 1 つを `<項目>: …` の文で投げる | 断る入力・受ける入力は同じ (`gn.domain.card_schema` が境界を見る)。W5 で HTTP 400 の本文に出るので、golden ではエラー文を意図した差として扱う |
| W2a | JSON の対になっていないサロゲートの escape (`"\ud800"`) | JS の文字列に孤立サロゲートとして入る | U+FFFD にする (UTF-8 の std::string に入れられない) | 取り込み元の JSON (latest.json・JSONL・Memoria の応答) にしか現れず、Node 版も DB へ書くときに U+FFFD になる。違うのは review の本文に埋める `JSON.stringify` の綴りだけ (`"\ud800"` と `"�"`) |
| W2a | JSON の入れ子の深さ | 上限なし (メモリまで) | 512 段で「malformed」 (LLM の出力なら位置の無い SyntaxError) | 再帰で読むための上限。Windows のスレッドのスタック (1 MiB) でも溢れない深さにする。取り込み元の JSON にこの深さは無い |
| W2a | frontmatter の 1 行の配列の入れ子の深さ | 上限なし (スタックまで) | 32 段で「malformed」 | 同じ。手で書く frontmatter にこの深さは無い |
| W2c | Memoria の時刻 (`updated_at` などの文字列) の `Date.parse` | ES の ISO 形に加えて V8 の古い書式の解釈 (`Jul 1 2026`・`2026/07/01`・RFC 2822 など) も受ける | ES の ISO 形と SQLite の `datetime('now')` の形 (`YYYY-MM-DD HH:MM:SS`、時差が無ければローカル時刻) だけ。ほかは「no valid update timestamp」 | Memoria が書くのはこの 2 つだけ (tasks は SQLite の `datetime('now')`、diary は UTC の ISO)。受けた形の値は夏時間の切り替わりまで V8 と同じ (`gn.text.js_compat` を東京とニューヨークで、`gn.readers.node_compat` をニューヨークで比べる) |
| W3a | 蒸留の prompt (Tier 2 の transcript) | 流したまま子プロセスの stdin / HTTP の本文へ書く (上限なし) | 渡す直前に 1 つの文字列にし、64 MiB を超えたら DistillationBackendError | `lapilli::process` と `portus::fetch` が文字列を受けるため。claude -p / Ollama の文脈に入る大きさよりずっと大きく、届くのは壊れた入力だけ。流している途中の失敗の文面 (`Failed to stream Claude CLI prompt` / `Ollama completion request failed`) は同じ |
| W3a | claude CLI の readiness の失敗の文面に入れる stderr | 頭の 4 KiB | stderr が 1 MiB までなら頭の 4 KiB (同じ)、それより長いと末尾 1 MiB の頭の 4 KiB | `lapilli::process` は stderr の末尾を残す。`--version` が 1 MiB を超える stderr を出すことは無い |
| W3a | Ollama (埋め込み) の応答が JSON の `null` のとき | `Cannot read properties of null` の TypeError | `Ollama /api/tags response is missing models[]` などの EmbeddingError | 壊れた応答の文面だけの差 (どちらも起動を止める) |
| W3c | `classifier.backend` が `jev` | 公開してよい判定だけを TypeSafe AI (Jev) へ送る | 起動時に ConfigError (`classifier.backend "jev" is not available in the C++ build; ...`) | Jev は使わないと決めた (8 の 10)。無言でローカルへ切り替えると「Jev を使っているつもり」の状態ができるので止める |
| W4a | ingest の未知の例外の要約 (`classifyIngestError`) | `<Error の name> code=<errno の名前> cause=<cause の name の連鎖> at <ファイル名:行:列>` | `<型の名前 (demangle)> code=<category>:<値> cause=<std::nested_exception の型の名前の連鎖>`。スタックのフレームは無い。std::exception でない例外は `unknown exception`。ZodError に当たるのは `SchemaError` と `ValidationError` | C++ の例外はスタックも name も持たない。どちらも本文を転記しない点は同じ |
| W4a | `followupDueWindow` の日数 | 安全な整数を超える積でも誤差のある数を返す | 日数 × 1 日のミリ秒が安全な整数を超えると `std::out_of_range` | int64 の桁あふれを避ける。設定の値 (14 日など) では届かない |
| W4a | outcome の行・一致率の行の語彙の外の値のエラー文 | zod の `ZodError` | `card outcome verdict is outside the vocabulary` などの ValidationError (値は載せない) | DB の CHECK を迂回した値だけで起きる。投げる・投げないは同じ |
| PG-a | カードのカテゴリの存在の検査 | トリガー (`RAISE(ABORT, 'clone_cards.category must exist in card_categories')`) | 本物の外部キー `clone_cards_category_fkey` (SQLSTATE 23503)。カテゴリの削除・改名も断る | SQLite は ALTER で外部キーを足せないのでトリガーにしていた。カテゴリを消す・改名する処理はどちらにも無い |
| PG-a | DB のエラー文 | SQLite のエラー文 (値を含むことがある) | `PostgreSQL statement rejected (SQLSTATE …, constraint …)` だけ (サーバの文面は載せない) | 値 (カードの本文など) をログや応答へ漏らさない。repository は SQLSTATE と制約名で振り分ける |
| W2c | Memoria の応答の大きさ | 上限なし | 16 MiB を超えたら「Memoria GET failed」 | Portus の fetch の上限 (外から増える入力に上限を置く)。一覧は 200 件ずつ、詳細は 1 件なので届かない |
| W5a | `GET /api/clone/stats/outcome` の `from`・`to` に ISO 8601 でない日付 (`1.5`・`-1`・`Dec 1 2026` など) | V8 の古い書式の解釈で読めるものは受ける (`-1` は 2001 年になる) | `Invalid instant: …` で 400 | 誤った日時が別の年として集計に入るのを防ぐ。epoch ms の整数と ISO 8601 の日付・日時は同じ |
| W5a | 入力の誤りの文面のうち、配列の欄に `length` という key を持つ object を渡したとき | `expected array, received object; Too small: expected unknown to be >=1` (zod の検査の副作用) | `expected array, received object` だけ | どちらも 400 |
| W5a | 対になっていないサロゲート (`"\ud800"`) を含む本文 | 応答にはそのまま返し、保存は U+FFFD | 読んだ時点で U+FFFD | 保存される値は同じ |
| W5a | `/ui/` と `/ui` | 画面を配る | 404 | UI は移さない (「決まったこと」) |
| W5a | `/readyz` の `buildStale` | `dist/` が `src/` より古い疑いがあれば true | いつも false | 1 つの実行ファイルなので、動いているソースとの食い違いが起きない |
| W5b | `genius query` と検索の応答の読み方 (`client/`) | 応答の契約が `.strict()` で、サーバが 2026-09 に足した `decidedBy`・`discardedAt`・`discardReason` を知らない。カードを 1 枚でも返すと `Genius query returned an invalid response` で落ちる (MCP と評価も同じ) | 3 つの項目を読み、ほかの知らない項目は捨てて読む | 項目を足しただけで使う側が止まらないように。必ずある項目と値の範囲の検査は同じ |
| W5b | 待ち受けを止めるとき (`SIGINT`・`SIGTERM`) に届いた新しい要求 | 接続を断る | 受けた要求の応答が終わるまで `503 {"error":"Server is shutting down"}` | 今の Portus には待ち受けだけを止める口が無い。受けた要求の応答と、走っている取り込みを待つのは同じ |
| W5b | 本文が 1 MiB を超える要求・`Transfer-Encoding: chunked` の要求 | JSON の 413・受ける | 平文の 413・411 | Portus の `HttpServer` が経路の前で断る。512 KiB〜1 MiB は Node 版と同じ JSON の 413 |
| W5b | 同じ名前が 2 度あるクエリ | 最初の値 | 最後の値 | Portus の読み方。使う側はどれも 1 度しか付けない |
| W5b | 同時に終わった取り込みの後の処理 (質問の生成など) | 重なった方を `already running` で落とす | 順に 1 本ずつ流す | 後から終わった run で動いた分も拾う |
| W5b | DB を直接使うコマンド (`reembed`・`categorize`・`seats propose`・`outcome followup`) の DB | `dataDir` の SQLite | `GENIUS_DATABASE_URL` の PostgreSQL | DB の決定 (8 の 1)。`genius migrate` だけは W6 まで SQLite が既定 |
| W5b | CLI の失敗の文面 | スタックまで出す。語彙の外の値は zod の問題の JSON の配列 | `Genius CLI failed: <文面>` の 1 行。語彙の外の値は `--domain: Invalid option: …` | 直し方が読めれば足りる。`parseArgs` の文面は同じ |
| W5b | 入口 | `node dist/cli.js`・`dist/server.js`・`src/eval/cli.ts` | 1 つの実行ファイルの `genius <command>`・`genius serve`・`genius eval` | |
| W5c | MCP の入力の誤りの文面 | zod の問題の JSON の配列 (`tools/call` は isError の結果、`initialize` などは -32603) | 同じ場所・同じ番号で、文面は `text: Too small: …` の形の 1 行 | 読んで直せれば足りる。断る入力は同じ |
| W5c | MCP の道具の呼び出しの並び | 数の上限なし | 同時に 4 本まで。残りは順番を待つ (その間も `ping` には答える) | スレッドの数に上限を置く |
| 運用 | Concordia の知らせの口の鍵 (`GENIUS_CONCORDIA_CLIENT_TOKEN`) | 無い。`/v1/chat` へ送る | 鍵があれば失敗 run の通知を `/v1/notices` へ送り、質問は Concordia に出さない。無ければ Node 版と同じ | C++ 版の Concordia には `/v1/chat` が無い (`spec/setup/ingest.md`) |

---

## 5. 安全の対応表 (同じ挙動で移すもの)

| 防御 (Node) | 場所 | C++ |
|---|---|---|
| loopback (`127.0.0.1`) bind の既定、公開 bind 時の起動ログ 1 行 | `config/` `server.ts` | `config/` `main.cpp` |
| origin の完全一致 (ワイルドカード・サブドメイン一致なし) | `api/middleware/origin-guard.ts` `config/allowed-origin.ts` | `api/middleware/origin_guard` |
| JSON の Content-Type guard | `api/middleware/json-content-type-guard.ts` | 同名 |
| API 本文 512 KiB、query batch 50、categories 32、各 list の limit 上限 | `api/app.ts` `routes/*` | `ServerLimits.body_bytes` + 手書きの検証 |
| 埋め込みは Ollama のみ、外部 embedding URL を設定時に拒否 | `config/` `embedding/` | 同じ |
| sensitive → public 昇格のサーバ側二重チェック、public card gate | `services/card-service.ts` `distill/public-card-gate.ts` | 同じ |
| Jev には `disclosure === "public"` だけ (振り分け + アダプタ内の二重チェック) | `classify/*` | 同じ |
| MCP / hook は public 固定・`sourceRef`・内部 ID・時刻を返さない・汎用エラー | `mcp/*` `client/query-contract.ts` | 同じ |
| claude CLI の tools・MCP・skills・session persistence の無効化、シェルを通さない | `distill/claude-cli-llm.ts` | `gn::process` (argv のみ) + 同じ引数 |
| ソースリーダは読み取り専用、I/O タイムアウト | `readers/*` | 同じ。読み込みは上限付き (Lorica で課金) |
| 設定不備・model 未 pull・backend 失敗は fail-fast (無言フォールバック禁止) | 全体 | 同じ |

新しく付ける上限 (Node では無制限だったもの) の例: 接続数・ヘッダ (Lapilli の既定 8 KiB / 64 接続)・読み書きの期限・
JSON の要素数と深さ・JSONL の 1 行の大きさ・ディレクトリ列挙数・子プロセス出力 (claude CLI の stdout / stderr)・Ollama 応答の大きさ。
値は実装の段で Manus の 3.2 / 3.3 と同じ形の表にする。

---

## 6. テストの移し方

- vitest 58 ファイル / 426 ケースを、同じ観点で `native/tests/<module>/<name>_test.cpp` (1 ファイル = 1 ctest) に移す。
  テスト名は TS の `it('…')` と同じ文言。`lapilli/test/check.hpp` を使う。
- 合成フィクスチャ (`test/fixtures/`) はそのまま使う。実データは使わない (CLAUDE.md)。
- 互換性 (golden): Manus と同じく、Node 実装を直接動かして HTTP 応答・CLI 出力・MCP 応答・蒸留プロンプトを
  `native/tests/fixtures/golden/*.json` に記録するスクリプトを置き、C++ 側と比較する。意図した差は 4 章の表と同じ形で明記する。
- 外部 (Ollama・claude CLI・Concordia・Elegantia・Jev) には繋がない。ローカルの偽 HTTP サーバと `test/fixtures/fake-claude.mjs` 相当の偽 CLI (C++ か sh) を使う。
- 境界テスト (上限ちょうど・+1・壊れた入力・巨大な入力) を各入力経路に。ASan + UBSan、TSan、fuzz (config・HTTP 本文・JSONL・MCP の 1 行) も他の移行と同じく。
- 性能テスト (`test/performance/query-performance.test.ts`) は同じしきい値で移す。

---

## 7. 進め方 (案)

1 PR = 1 段。各段で TS 版は動いたまま (切り替えは最後)。

| 段 | 内容 | 終わりの条件 |
|---|---|---|
| W0 (済) | `native/` の骨組み: CMake (Portus・Lorica・Lapilli `cpp/sqlite`・SQLite + sqlite-vec の amalgamation)、`gn::db` (DB を開く)、テストの枠、CI (Release / ASan+UBSan / TSan) | 4.1 の検証をテストとして持つ (`gn.db.node_compat`: Node 版が作った DB を開いて KNN) |
| W1a (済) | db のマイグレーション (実行の仕組み + 13 本)・migration が使う domain の統制語彙 | Node 版と同じスキーマを SQL の文面まで同じに作る・Node 版の版 8 の DB を C++ で 13 まで上げる (`gn.db.node_compat`) |
| W1b (済) | config (`genius.config.json` の読み込み・環境変数の上書き・検証・解決、Excubitor catalog からの Elegantia の port) と `genius migrate` | `test/config-loader.test.ts`・`config-missing-cli.test.ts`・`elegantia/catalog-port.test.ts` を同名で移植、URL 検査を Node 版と突き合わせる (`gn.config.url_compat`)、`genius migrate` を別プロセスで起こして config 無しで非 0 |
| W1c (済) | domain (カードの型と検証) / cards / categories / embedding (codec・vector store・cache・model registry) | TS のテストを同名で移植、Node 版で作ったカード・ベクトル・キャッシュを C++ で読み、同じ入力から C++ が書いた行が Node 版と列の値まで同じ (`gn.cards.node_compat`) |
| W2a (済) | readers の共通部分 (cursor・batch・ファイルの列挙と mtime・Markdown と frontmatter)・Markdown の 3 種 (memory・session-logs・channel-archives)・review、JS と同じ数値と JSON (`gn::text` `gn::json`) | TS のテストを同名で移植、癖のあるファイルのディレクトリを Node 版と C++ 版で読んで結果を綴りまで比べる (`gn.readers.node_compat`、mtimeMs・並び・cursor・本文・metadata・エラー文)、数値と JSON を Node と突き合わせる (`gn.text.js_compat`) |
| W2b (済) | JSONL の 2 種 (claude・codex)・transcript の流し読み (readline と同じ行の区切り)・Concordia session id の取り出し | `test/readers/jsonl-readers.test.ts` を同名で移植、`gn.readers.node_compat` に JSONL を足す (流し読みの本文と途中のエラー・budget を付けて読み進めた各回の cursor・session id) |
| W2c (済) | Memoria (HTTP、`portus::fetch`) と registry、JS と同じ `Date.parse` とローカル時刻の年月 (`gn::text::js_date_parse`)・`encodeURIComponent` | `test/readers/memoria-reader.test.ts` と registry のケースを同名で移植、`gn.readers.node_compat` に Memoria を足す (同じ偽の応答を両方へ渡し、時刻の解釈・ページ送り・id の符号化・BOM・不正な UTF-8・エラー文まで比べる)、`gn.text.js_compat` に `Date.parse` を足して東京とニューヨークの 2 つの TZ で比べる |
| W3a (済) | 蒸留の LLM の backend (claude-cli は `lapilli::process`、ollama は `portus::fetch`)・JSON の取り出しと検証と頼み直し (json-completion)・埋め込みの Ollama のクライアント・reembed、V8 の `JSON.parse` のエラーの位置 (`gn::json::v8_json_error_position`) | `test/distill/json-completion.test.ts`・`backend-readiness.test.ts`・`test/embedding-client.test.ts`・`test/reembed.test.ts` を同名で移植 (偽の claude CLI は C++ の実行ファイル)、`gn.distill.json_completion_compat` で LLM の出力の並びを Node 版と C++ 版に渡して取り出せた値・失敗の文面・頼み直しの指示を比べる、`gn.text.js_compat` に壊れた JSON の SyntaxError の位置を足す |
| W3b (済) | distillation-service・public gate・カテゴリの語彙、LLM が返すカードの検証 (zod v4 と同じ issue を同じ順に出す `gn::distill::OutputCheck`) | `test/distill/distillation-service.test.ts`・`public-card-gate-security.test.ts`・`prompt-calibration.test.ts` を同名で移植、`gn.distill.distillation_compat` で本物の DistillationService を Node 版と C++ 版で動かし、LLM への依頼・保存したカード・置き換え・警告・失敗の文面を比べる |
| W3c (済) | classify はローカルのテキスト LLM (`TextLlmClassifier`) と `create_classifier` だけ。Jev (TypeSafe AI) と開示の振り分けは移さない (8 の 10) | TS に専用のテストが無いので C++ 版でテストを足し、`gn.classify.classify_compat` で本物の TextLlmClassifier を Node 版と C++ 版で動かして依頼と判定・失敗の文面を比べる。`test/classify/jev-classifier.test.ts`・`disclosure-routing.test.ts` は移さない (TS 版と一緒に W7 で消える) |
| W4a (済) | DB を使わない判断の規則: outcome の返信の読み方・期間・一致率・投稿文、席のラベルと確定、アーカイブの閾値、Elegantia への写しと対象の判定、ingest の失敗の分類と終わったセッションの末尾の未回答。Augur の契約 C-1〜C-7・C-9・C-10 を C++ へ付け替え (これで 11 本すべて) | 対応する TS のテストのうち DB を使わない describe を同名で移植、`gn.outcome.judgment_compat` で癖のある入力 (全角・サロゲートの切れ目・パスの形) を Node 版と C++ 版に渡して結果を綴りまで比べる |
| PG-a | `gn::pg` (libpq で `portus::DbPool` を実装、Actio の方式)・PostgreSQL 版の v13 の基準スキーマとマイグレーションの実行 (advisory lock)・`genius migrate --postgres`・CI に PostgreSQL 16 + pgvector | 本物の PostgreSQL で制約違反・期限切れ・プールの上限・同時の migrate・スキーマの CHECK と外部キー・正確な L2 の近傍を確かめる (`gn.pg.*`) |
| PG-b (済) | cards・categories・revisions の repository を PostgreSQL へ (`PgCardRepository`・`PgCardRevisionRepository`・`PgCategoryRepository`)。検証・整形・置き換えの鎖の検査は SQLite 版と同じ `cards/card_rules` を使う。PostgreSQL の版 14 (書き込み版の表とトリガ・改訂の挿入順の連番・カテゴリの初期の語彙) | W1c のテストを PostgreSQL で同名で通す (ケースは `*_cases.inc` を SQLite 版と共有)。SQLite と揃える所 (LIKE の ASCII だけの大文字小文字・wildcard・escape なし、COLLATE "C" のバイト順) をどちらの版でも同じケースで確かめる。別接続の commit を書き込み版が拾い、rollback は拾わない |
| PG-c (済) | embedding (vector store・cache・model registry・reembed) を PostgreSQL へ (`PgVectorStore`・`PgEmbeddingCache`・`PgEmbeddingModelRegistry`・`PgReembedService`)。記憶は `EmbeddingCacheStore` の口、入れ替えの手順は `reembed_core` を SQLite 版と共有。`pg::Session::transaction` を入れ子にできるようにした (内側は SAVEPOINT) | 同じベクトルから SQLite 版 (vec0) と同じ近傍・距離を返す (ケースは `*_cases.inc` を SQLite 版と共有、float32 の L2 距離を 1e-6 で比べる)。記憶のバイト列が同じ。入れ替えの途中の失敗で古い索引とモデルが残る |
| W4b-1 (済) | feedback・outcome・seats の repository と service を PostgreSQL で (`PgCardFeedbackRepository`・`CardFeedbackService`・`PgCardOutcomeRepository`・`PgOutcomeFollowupRepository`・`CardOutcomeService`・`PgSeatRepository`・`SeatProposalService`)。版 15 で `card_feedback.seq` (評価の新しい順の同じミリ秒の中、SQLite 版の rowid に当たる)。評価の記録はカードの行を `FOR UPDATE` で押さえる (Node 版の BEGIN IMMEDIATE に当たる)。SQLite 版は作らない | TS のケース (評価のアーカイブ・人が戻した後の抑止・同じミリ秒・public だけの経路・outcome の上書きと期間・席の提案と確定と進み具合) を PostgreSQL で通す。同じカードへの並んだ評価でアーカイブが 1 回だけ |
| W4b-2 (済) | questions の DB を使う中核を PostgreSQL で (`PgQuestionRepository`・`PgQuestionQueueRepository`・`PgGapRepository`・`ContradictionDetector`・`QuestionGenerationService`・`QuestionAnswerService`)。版 16 で `question_targets.seq` (根拠を記録した順に読む、SQLite 版の rowid に当たる)。追加は questions を EXCLUSIVE で、遷移は質問の行を FOR UPDATE で押さえる。矛盾の近傍は vec0 の一時表に代えてメモリの上で正確な L2 距離で取る。回答から作るカードはカードの書き込みの口 (`QuestionCardPort`) を通す (実体は W4b-4 のカードの service) | TS のケース (キューの選び方・遷移の拒否・回答の保存とやり直し・矛盾の負けの置き換え・整理の対象の置き換え・gap の優先順・public のゲート・上限・situation だけの近傍と judgment だけの類似度) を PostgreSQL で通す。2 本の接続から同時に足しても maxOpen を超えない |
| W4b-3a (済) | ingest を PostgreSQL で (`PgIngestStateStore`・`PgIngestRunStore`・`PgIngestFailureStore`・`IngestService`・`JsonlIngestLogger`・`EndedSessionDistiller`)、Concordia のセッションの状態 (`ConcordiaSessionStatusClient`・`TranscriptSessionOrigins`)、終わったセッションの質問の掃除 (`EndedSessionQuestionSweeper`)・取り込みの後の処理 (`IngestQuestionHook`)。run はそれぞれ自分のスレッドで走り、store は呼び出しごとに pool から接続を借りる。リーダの呼び出しと jsonl の追記は別のスレッドで上限まで待つ。版 17 で `ingest_failures.mtime_ms` を小数の ms に | TS のケース (ingest-service・失敗の隔離・Elegantia の件数・jsonl の logger・終わったセッションの蒸留と質問の掃除・Concordia の状態) を同名で移す (ingest は PostgreSQL の store で)。run の進み具合が走っている間に見える、返らないリーダの呼び出しが run を止めない |
| W4b-3b (済) | Elegantia への登録 (`ElegantiaClient`・outbox の PostgreSQL 版 `PgElegantiaOutbox`・`ElegantiaQualityRouter`)、Concordia の genius のチャンネル (`ConcordiaQuestionChannel`)、補完質問の中継 (`DiscordQuestionRelay`) と「結果は?」の中継 (`OutcomeFollowupRelay`)、失敗した run の通知 (`ConcordiaRunNotifier`)、設定から組み立てる関数 (無効なら理由を 1 行出す)。DB の口は関数で受け取り、配線は W6 | TS のケース (elegantia-client・quality-router・concordia-run-notifier・discord-relay・outcome-followup の relay) を同名で移す (outbox と「結果は?」は PostgreSQL で)。送ってよい欄だけを送ること、届かないときに outbox に残ること、同時に走る flush が同じ行を二度判定しないこと |
| W4b-4 (済) | stats・query・services を PostgreSQL で (`PgStatsRepository`・`QueryService`・`PgQueryLogStore`・`PgQueryVectorPort`・`CardService`・`PgDistillationCardGateway`・`CategorizeBackfillService`・`HealthService`・`QuestionQueueService`)。`CardService` が `QuestionCardPort` の実体で、service はどれも呼び出しごとに pool から接続を借りる (LLM と埋め込みを待つ間は返しておく)。recall@k の計算 (`eval/recall`) も入れた | TS のケース (`test/services/*`・`query-log`・`ingest-idempotency`・`ended-session-discard` の取り込み) を同名で PostgreSQL で通す。transcript → リーダ → 蒸留 → カードの service → PostgreSQL を通しで動かし、終わったセッションの末尾が discarded のカードになる。`gn.services.node_compat` で本物の CardService・QueryService・重複の検出・統計・書き出しを同じ手順で Node 版 (SQLite) と C++ 版 (PostgreSQL) で動かし、1 手ごとの結果と失敗の文面を比べる |
| W4c (済) | 行動ログからの outcome の案 (`spec/feature/outcome-lifelog.md`、細部は §11): PostgreSQL の版 18 (`card_outcome_proposals`・`card_outcome_proposal_attempts`)、Memoria の行動ログの読み手 (`MemoriaLifelogReader`)、ローカルの絞り込みと判定 (`OutcomeProposer`)、確定の service (`OutcomeProposalService`)、「結果は?」の配信への案の欄と `確定`・`却下` の返信。HTTP と CLI の入口は W5。Node 版には作らない | 偽の Memoria と偽の Ollama で「外へ出る呼び出しが無い」こと、本文が DB に残らないこと、確定・修正・却下の記録 (`gn.outcome.lifelog_reader`・`gn.outcome.pg_outcome_proposal`) |
| W5a (済) | HTTP API の経路・入力の検証・応答の形 (`src/api/`、通信の層に依らない部分)。`/ui/` は除く。Node 版に無い `outcome-proposals` の 3 本 (`spec/feature/outcome-lifelog.md` §6・§7) を足す | 偽の services の上で 300 余りの要求の status・本文の綴り・services が受けた入力が Node 版と全件一致 (`gn.api.node_compat`、意図した差を除く) |
| W5b (済) | 通信の層 (Portus の `HttpServer`、`runtime/http_transport`)・service と取り込みの組み立て (`runtime/genius_runtime`)・`genius serve`・`/healthz` `/readyz`・Genius 自身の API のクライアント (`client/`)・CLI の全コマンドと、Node 版に無い `outcome propose|proposals|confirm|correct|reject`・`genius eval` | `test/api/clone-api.test.ts`・`test/runtime/*`・`test/cli.test.ts`・`test/client-http.test.ts`・`test/eval-recall.test.ts` を同名で移植。100 余りのコマンドの送る要求・標準出力・終了コード・文面と、応答・接続先・正解データの読み方が Node 版と一致 (`gn.commands.cli_node_compat`)。本物の DB とソケットの上でサーバと CLI を往復させる (`gn.commands.pg_cli`) |
| W5c (済) | MCP (`genius mcp`、stdio、手書きの JSON-RPC)。`initialize`・`ping`・`tools/list`・`tools/call`・`notifications/cancelled` | `test/mcp-smoke.test.ts` を同名で移植。40 余りの行を本物の SDK のサーバと C++ 版に渡し、応答の行の綴り (`tools/list` の JSON Schema を含む) と Genius への要求が一致 (`gn.mcp.node_compat`)。SDK のクライアントから C++ の実行ファイルに繋いで `mcp-smoke` が通ることも手元で確かめた |
| W6 | 切り替え (手順の案は [`cpp-port-cutover.md`](cpp-port-cutover.md)。データの移行の道具 `genius migrate-data` は済み): `excubitor.catalog.yaml` の `command` を C++ の実行ファイルに (他リポの慣行どおり `runtime: node` のまま)、`viewer` を外す、本社の Windows 確認、spec/README の更新 | 本社で起動スモークと 1 日分の ingest |
| W7 | TS 版の撤去 (`src/`・`test/`・`ui/`・npm 依存)。golden の記録スクリプトだけ撤去時点の値で固定。**C++ 版が本番で動いたのを確かめた後** に行う (2026-12-15 決定)。hooks は Node のまま残す | W6 の起動スモークと 1 日分の ingest が通っていること |

---

## 8. 人間の判断が要ること

1. **PostgreSQL への移し方 (決定: PostgreSQL にする、2026-12-14)。** 設計 (PG-a で実装した分を含む):
   - **接続先**: 環境変数 `GENIUS_DATABASE_URL` (`postgres://` か `postgresql://` の URI)。`genius.config.json` は Node 版と共有で
     zod の `.strict()` が知らない項目を断るうえ、パスワードを設定ファイルに書かないため。パスワードは URL か libpq の `~/.pgpass` で渡す。
     無ければ ConfigError で止める (SQLite へ黙って戻らない)。URL の `options` (search_path など) は残し、プールの `statement_timeout` を後ろに足す。
   - **置き場所**: どこでもよい。MELPOT の Genius は MELPOT PC の PostgreSQL に置く。Excubitor catalog に DB の依存を書くかは W6 で決める。
   - **版**: PostgreSQL 16 以上 (`IS JSON ARRAY` の CHECK を使う。migrate が `server_version_num` を確かめて止める) と pgvector。
   - **ドライバ**: `gn::pg` が `portus/db.hpp` の DbPool / DbConnection を libpq で実装する (Actio の `cpp/src/db/postgres_*` と同じ方式:
     非同期の API と poll で絶対の期限、1 行ずつ受ける、遊んでいる接続は捨てて張り直す)。引数はすべて文字列 (Portus の約束)。
     制約違反などは `StatementRejected` (SQLSTATE と制約名だけを持ち、サーバの文面は持たない)、期限切れは `DbTimeout`、
     結果が読み切れなかった接続は捨てる。repository は `gn::pg::Session` (1 本借りて文ごとに期限を付ける・`transaction`) を通す。
   - **スキーマ**: SQLite 版の v13 (001〜013) を 1 本の基準 (版 13、`baseline_from_sqlite_v13`) にまとめる。SQLite 版は v13 で止め
     (Node 版は機能を足さず W7 で消す)、v14 以降は PostgreSQL 版だけに足す。型は時刻と件数が BIGINT、REAL が DOUBLE PRECISION、BLOB が BYTEA、JSON の配列は TEXT のまま
     (Node 版と同じ綴りを持つ) で `IS JSON ARRAY` を CHECK。カテゴリの検査は外部キー (4.6)。1 本ずつトランザクションで当て、
     各トランザクションの頭で `pg_advisory_xact_lock` を取る。
   - **SQLite に合わせる所 (PG-b)**: 書き込み版は SQLite の `PRAGMA data_version` に代えて、v14 の `genius_write_versions` を
     `clone_cards` の行ごと・TRUNCATE のトリガで進める (別接続の commit を拾い、0 行の UPDATE と rollback は拾わない)。改訂の同じミリ秒の
     中の順は rowid に代えて v14 の `seq` (IDENTITY)。文字列の並びと比較は `COLLATE "C"` (BINARY と同じバイト順)。本文の検索は SQLite の
     LIKE と同じく ASCII だけ大文字小文字を畳み (`translate`)、`%` `_` は wildcard、`ESCAPE ''`。カテゴリの初期の語彙 (SQLite 版の
     migration 3・9 の 9 件) は v14 で入れる (基準は表しか作らない)。
   - **SQLite に合わせる所 (PG-c)**: ベクトルは SQLite 版と同じく float32 に丸めて pgvector の text 形式で送る。丸めて ±Infinity になる値は
     pgvector が受けないので EmbeddingError (SQLite 版は Infinity のまま保存する。Ollama が返さない値なので意図した差)。KNN は k の 4 倍の
     候補を全件の正確な L2 距離で取り、active なカードと絞り込みで落として k 件に詰める (vec0 と同じ手順)。距離が厳密に等しい候補は
     card_id のバイト順 (vec0 は内部の rowid 順)。埋め込みの記憶の BYTEA は `encode` / `decode` の 16 進で受け渡す (`bytea_output` に依らない)。
   - **SQLite に合わせる所 (W4b-1)**: 評価の新しい順の同じ created_at の中は rowid に代えて v15 の `card_feedback.seq`。評価の記録の
     transaction はカードの行を `SELECT … FOR UPDATE` で押さえる (SQLite 版の BEGIN IMMEDIATE に当たる。同じカードへの評価が別の接続から
     並んでも、記録の時刻の床・集計・アーカイブの判定が順に流れる)。id の並びは `COLLATE "C"`、複数のカードの一括取得は `IN ($1, …)`。
   - **SQLite に合わせる所 (W4b-2)**: 質問の根拠は v16 の `question_targets.seq` の順 (SQLite 版は索引から rowid 順に読む)。gap の検出の
     `ORDER BY` で NULL を取りうる列は `NULLS FIRST` を明示する (SQLite の ASC は NULL が先、PostgreSQL は後)。改訂の `changed_fields` は
     `json_array_elements_text` で開く。質問の追加は `LOCK TABLE questions IN EXCLUSIVE MODE` (上限の判定と挿入の間に別の接続が割り込まない)。
   - **SQLite に合わせる所 (W4b-3a)**: 失敗した文書は v17 で `mtime_ms` を `DOUBLE PRECISION` に (リーダの mtimeMs は小数の ms。SQLite の
     INTEGER の列は REAL をそのまま持てるが、PostgreSQL の BIGINT は小数の綴りを断る)。失敗の一覧の並びの source・locator は `COLLATE "C"`。
     distill_runs.notes の JSON は Node 版と同じ綴りで読み書きし、failedDocuments・elegantia の無い古い行も読む。
     複数の id の一括取得は `= ANY($1::text[])` (W4b-1・W4b-2 の `IN ($1, …)` を直した。1 文の引数は Portus の上限 `db_max_params` = 64 までで、
     質問のキューの 1 ページ (200 件) を引けなかった)。
   - **C++ 版で変えた所 (W4b-3a)**: Node 版の Promise は C++ 版ではスレッド。時間切れにしたリーダの呼び出しは止められないので、戻るまで同じ
     リーダへ次の呼び出しを渡さない (その間の文書は「前の呼び出しが戻っていない」で失敗し、ingest_failures から --retry-failed で読み直せる)。
     jsonl の追記が返らないときは、その書き込みのスレッドを置き去りにして新しいスレッドで後ろの行を書く (Node 版のチェーンを進めるのと同じ)。
   - **C++ 版で変えた所 (W4b-3b)**: Concordia の chat (質問の口・run の通知) は Node 版では待ちの上限が無いが、Portus は上限が要るので 10 秒にした
     (loopback の相手に十分な長さ)。run の通知の再処理のコマンドは `node dist/cli.js ingest` ではなく `genius ingest` (C++ 版の 1 つの実行ファイル。
     W5 の CLI がこの引数 `--sources`・`--tier2`・`--retry-failed` を受けること)。outbox の `last_error` に載せる例外の名前は名前空間を落とした型の
     名前 (TS の error.name に揃える)。Elegantia の `timeoutMs` は組み立てのときに正の整数かを確かめる (Node 版は AbortSignal.timeout の中で落ちる)。
   - **SQLite に合わせる所 (W4b-4)**: カードを足す・置き換える transaction は、Node 版の BEGIN IMMEDIATE に代えて advisory lock で 1 本ずつ流す
     (`cards/pg_card_store_lock`)。置き換えは前のカードの行を先に押さえてから足す (評価のアーカイブと待ち合わないため)。検索の候補は近い順に
     k の 4 倍を取ってから絞り込む (足りなくなっても取り直さない)。重複の検出は pgvector のコサイン距離 (`<=>`、`vec_distance_cosine` と同じ 1 - cos)。
     同じ距離・同じ created_at の並びは id のバイト順で決める (SQLite 版は入れた順)。統計は 1 つの文でまとめて数え、書き出しと埋め戻しは
     1 つの snapshot をページに分けて読む (Portus の 1 回の結果の上限は 1024 行・16 MiB)。
   - **C++ 版で変えた所 (W4b-4)**: 重複の閾値がちょうど 1 のとき、Node 版は丸めで距離が -1e-8 になった同じベクトルを拾うことがあるが、C++ 版は
     拾わない (pgvector が 0 に詰める)。検索の点が同じ 2 枚の並びは id のバイト順 (Node 版は localeCompare。ULID では同じ)。`query_log` の読み出しは
     1 回 1024 件まで。警告の文面の例外の名前は C++ の型の名前 (`std::runtime_error` など)。
   - **ベクトル**: `clone_vec` は `vector(1024)`。vec0 の既定と同じ L2 距離 (`<->`) で、索引を張らずに全件の正確な距離で探す
     (Node 版と同じ近傍を返すため。HNSW などの近似索引は件数が増えてから判断する)。
   - **データの移行**: W6 の切り替えで SQLite → PostgreSQL を 1 回だけ流す。Node 版は切り替えまで SQLite のまま。W1a〜W1c の SQLite の実装は
     移行ツールの読み手として残し、既定の `genius migrate` も W6 までは SQLite (`--postgres` で PostgreSQL)。
   - **段**: PG-a (ドライバ・スキーマ・migrate、済) → PG-b (cards・categories、済) → PG-c (embedding、済) → W4b-1 (feedback・outcome・seats、済) → W4b-2 (questions、済) → W4b-3a (ingest、済) → W4b-3b (外との送受信、済) → W4b-4 (services・query・stats、済) → W4c (行動ログからの案、済)。
   - **テスト**: `GN_TEST_DATABASE_URL` のサーバにテストごとの使い捨てスキーマを作る。URL が無ければ ctest で「飛ばした」(77) になり、
     CI は `GN_REQUIRE_TEST_DATABASE=1` で無いことを失敗にする (pgvector/pgvector:pg16 のサービス)。
2. ~~MCP を手書きするか~~ → 手書き (4.6 の受け入れに含む)。
3. ~~harness hook~~ → Node のまま残す。
4. ~~claude CLI の解決方針~~ → Nexus に任せる (上の「決まったこと」)。
5. ~~Augur の契約~~ → C++ に付け替える。`augur.contracts.json` は `importFrom` が 1 つなので TS と C++ を 1 つの manifest に
   同居させられない。`native/` を別の Augur project にして (`augur ... --project native`)、関数を移した段で契約を C++ 側へ足す。
   W3 までに移した C-8 (`catalog_service_port`)・C-11 (`resolve_claude_model`) に続き、W4a で C-1〜C-7・C-9・C-10 も付け替えた (11 本すべて)。
   ランタイム (`native/augur_runtime/augur/contract_runtime.hpp`) は `augur contracts runtime sync` の生成物で、手で直すと
   sha256 がずれる。警告が出たら Augur の template を直して写し直す。ルートの TS 用の manifest は W7 で消す。
6. ~~Lorica のコミット~~ → `5e8281b` に決めた (上の「決まったこと」)。
8. ~~Portus の上流の不具合~~ → Portus PR #6 で直ったので `0c68522` に上げた (2026-12-14)。
7. ~~Windows の確認の担当~~ → 本人が後で実機で行う (クラウドでは Linux でしか確かめられない、4.5)。
9. ~~Memoria の notes が Tabula へ移った件~~ → **(a) Tabula が local モードのときだけ読む** (2026-12-14)。Memoria `90f85f7` は
   `/api/notes` に 410 を返すので、notes は Memoria の Tabula 中継 (`/api/tabula/pages` を `nextOffset` で送り、詳細は
   `/api/tabula/pages/:id`) から読む。`/api/tabula` の `mode` が `local` 以外 (shared は他人の共有記事も返す) なら、警告を 1 行出して
   notes を飛ばす (diary と tasks は読む)。`mode` が無い応答は失敗にする。locator は `notes/<Tabula の page id>`。古い `/api/notes/<id>` の
   native_id は retry で「invalid Memoria endpoint」になる。Node 版と C++ 版の両方を直し、`gn.readers.node_compat` で警告まで比べる。
10. ~~TypeSafe API (Jev) へ名乗る名前~~ → **Jev は使わない** (2026-12-14)。C++ 版は判定をローカルのテキスト LLM だけで行い、
   `classifier.backend` が `jev` の設定では黙ってローカルへ切り替えずに起動を止める (4.6)。TS 版の Jev の経路は W7 で TS 版と一緒に消える。
