# Genius C++ 版 (`native/`、移行中)

Node + TypeScript の Genius (`src/`) を C++ へ移している途中のもの。計画・依存の方針・段取りは
[`spec/plan/cpp-port.md`](../spec/plan/cpp-port.md)。切り替え (W6) までは Node 版が本番。`genius serve` は動くが、本番ではまだ起動しない。

## 今あるもの (W0・W1a・W1b・W1c・W2a・W2b・W2c・W3a・W3b・W3c・W4a・PG-a〜c・W4b-1〜4・W4c・W5a〜c)

| 場所 | 内容 |
|---|---|
| `cmake/GnDependencies.cmake` | 依存の組み立て (Lorica・Portus・Celeritas・Lapilli `cpp/sqlite` と `native/` は submodule、SQLite と sqlite-vec はハッシュ固定の取得物) |
| `src/db/` | DB を開く (`src/db/database.ts` の移植)・sqlite-vec の静的登録・マイグレーションの実行 (`src/db/migrate.ts`) |
| `src/db/migrations/` | マイグレーション 13 本 (1 本 = 1 ファイル)。SQL の文面は TS と同じ (`sqlite_master` に残る文面まで揃える) |
| `src/pg/` `src/pg/migrations/` | PostgreSQL (計画書 8 の 1)。libpq で `portus::DbPool` を実装する接続とプール (Actio の方式)・`Session` (文ごとの期限と transaction)・SQLite 版 v13 と同じ形の基準スキーマ (版 13)・PostgreSQL 版だけの版 14〜17 (書き込み版・改訂と評価と質問の根拠の挿入順・カテゴリの初期の語彙・失敗した文書の小数の mtime)・マイグレーションの実行 (advisory lock)・文字列の値の読み書き (`values`)。接続先は `GENIUS_DATABASE_URL` |
| `src/domain/` | カード・カテゴリの型と検証 (`src/domain/card.ts`・`category.ts` の zod スキーマの移植)、マイグレーションの CHECK が使う統制語彙と上限 (TS の domain/ が正本の値) |
| `src/text/` `src/clock/` `src/ids/` | JS と同じ挙動の文字列処理 (`trim` の空白・UTF-16 の長さと順・`Number(string)`・`String(number)`・UTF-8 の復号・`Date.parse`・`encodeURIComponent`)、時計、ULID |
| `src/json/` | JS の値としての JSON。key の並び (配列 index の key が先) と `JSON.parse` / `JSON.stringify` を Node と同じにする |
| `src/readers/` | 取り込み元のリーダ (`src/readers/` の移植)。cursor・batch・Markdown の 3 種・review・JSONL の 2 種 (transcript は全文を持たずに流す)・Memoria (loopback の HTTP を `portus::fetch` で GET だけ)・registry。7 種すべて |
| `src/cards/` `src/categories/` | カードの保存・版 (revision)・置き換えの鎖・グループのキャッシュ、カテゴリの統制語彙 (`src/cards/`・`src/categories/` の移植)。DB に依らない規則 (`card_rules`・`card_revision`) を SQLite 版と PostgreSQL 版 (`pg_*`、PG-b) の repository が共有する |
| `src/embedding/` | ベクトルの codec・vec0 の保存と KNN・埋め込みキャッシュ・モデルの記録・ローカルの Ollama のクライアント・モデルの入れ替え (reembed) (`src/embedding/` の移植)。PostgreSQL 版 (`pg_*`、PG-c) は pgvector で、記憶の口 (`EmbeddingCacheStore`) と入れ替えの手順 (`reembed_core`) を SQLite 版と共有する |
| `src/distill/` | 蒸留の LLM の backend (claude-cli は `lapilli::process` でシェルなしに起動、ollama は `portus::fetch`)・LLM の出力から JSON を取り出して検証し頼み直す (json-completion)・LLM が返すカードの検証 (zod と同じ issue を同じ順に出す)・カテゴリの語彙・公開の確認 (public gate)・蒸留のサービス (distillation-service) |
| `src/classify/` | 判定 (yes/no とラベル選び)。ローカルのテキスト LLM だけ (Jev は使わない。設定が jev なら起動を止める) |
| `src/outcome/` `src/seats/` `src/feedback/` | 判断の結果 (返信の読み方・訊く期間・一致率・「結果は?」の投稿文)・席 (判定のラベル・人間の確定)・評価のアーカイブの閾値。DB を使う部分 (評価の記録とアーカイブ・outcome の記録と一致率・「結果は?」の配信の記録・席の提案と確定) は PostgreSQL 版だけ (`pg_*` と `*_service`、W4b-1)。「結果は?」の配信と返信の取り込み (`OutcomeFollowupRelay`、W4b-3b)。`outcome/lifelog/` は行動ログからの outcome の案 (Memoria を読む → ローカルの埋め込みで絞る → ローカルの LLM が案を作る、W4c。C++ 版だけ)、確定は `OutcomeProposalService` |
| `src/questions/` | 能動学習の質問: 型・入力と LLM の出力の検証 (DB を使わない部分) と、PostgreSQL 版のキュー・gap と矛盾の検出・質問の生成・回答からのカード (`pg_*` と `*_service`、W4b-2)、終わったセッションの質問の掃除と取り込みの後の処理 (W4b-3a)、Concordia の genius のチャンネルと補完質問の Discord の中継 (W4b-3b) |
| `src/query/` | 検索 (点の付け方・1 回の埋め込みでまとめて引く `query_many`・検索ミスの計測の記録点) と、query_log の PostgreSQL 版・起動時の保持期間の削除 (W4b-4) |
| `src/services/` | PostgreSQL 版の service (W4b-4): カード (`CardService`、公開の確認 → 埋め込み → カードとベクトルを 1 つの transaction で)・蒸留の保存先・検索のベクトルの口・カテゴリの埋め戻し・死活と準備・質問のキュー。どれも呼び出しごとに pool から接続を借り、別々のスレッドから呼んでよい |
| `src/stats/` `src/eval/` | 統計の集計と公開の書き出し (PostgreSQL 版)・検索の再現率 recall@k の計算と正解データ (JSONL) の読み込み |
| `src/ingest/` | 取り込みの失敗の分類 (本文を転記しない要約・絶対パスを伏せる)・終わったセッションの末尾の未回答の判断 (W4a)。取り込みの run (`IngestService`、run ごとのスレッド・リーダの時間切れ)・logs/ingest.jsonl・終わったセッションの蒸留・PostgreSQL 版の cursor・run・失敗した文書 (`pg_*`、W4b-3a)、失敗した run の Concordia への通知 (W4b-3b) |
| `src/sessions/` | Concordia のセッションの終わりの状態 (`GET /v1/sessions/:id`、loopback だけ)・カードの source_ref から元のセッションを引く |
| `src/net/` | HTTP の 1 往復の差し替え口・応答を `Response#json` と同じに読む・Ollama のモデル名の比べ方 |
| `src/config/` | `genius.config.json` の読み込み・環境変数の上書き・検証・解決 (`src/config/` の移植)。port 4230 などはここから引く |
| `src/elegantia/` | Excubitor catalog から Elegantia の port を読む限定パーサ (`src/elegantia/catalog-port.ts`)・カードを Elegantia のアンチパターンへ写す規則と対象の判定・保存したカードの受け口 (`SavedCardSink`)。Elegantia への登録のクライアント・outbox (PostgreSQL 版 `PgElegantiaOutbox`)・判定と送信 (`ElegantiaQualityRouter`、W4b-3b) |
| `src/log/` | 運用者に見せる警告の受け口 (既定は stderr)・例外の型の名前 (警告に文面の代わりに載せる) |
| `src/contracts/` `augur.contracts.json` `augur.inject.json` `augur_runtime/` | Augur の契約の C++ 版 (`native/` は別の Augur project、`augur ... --project native`)。`augur_runtime/` は `augur contracts runtime sync` の生成物なので手で直さない |
| `src/api/` `src/api/routes/` | HTTP の経路 (W5a)。`ApiApp::handle` が要求 1 件を応答にする (Origin・Content-Type・本文の上限・経路・入力の検証・応答の JSON)。通信の層と service の実体は知らない (`ApiServices` の口で受ける)。`/ui/` は無い |
| `src/client/` | Genius 自身の HTTP API のクライアント (loopback だけ、W5b)。入力と応答の約束の検証・接続先の決め方。CLI・評価・MCP が使う |
| `src/mcp/` | 標準入出力の MCP サーバ (`genius mcp`、手書きの JSON-RPC、W5c)。道具は `genius_query` と `genius_card_feedback`。public のカードだけを id・出典なしで返す |
| `src/runtime/` | 設定から全部を組み立てる (`GeniusRuntime`、W5b)・取り込みの後の処理の配線・Portus の `HttpServer` から `ApiApp` を呼ぶ通信の層 (`HttpTransport`)・終了の順番と合図 |
| `src/wire/` | サービス間の接続 ([`service-link.md`](../spec/interface/service-link.md))。Celeritas の `Node` と、Cernere の登録での相手の確かめ (`ServiceLink`)・番号と断り方 (`contract`)・受ける操作 (`reads`)・設定 (`link_config`)。設定しなければ開かない |
| `src/data_migration/` | Node 版の DB (SQLite、版 13) の中身を PostgreSQL へ移して両側を比べる (切り替えの時に 1 度だけ使う。[`cpp-port-cutover.md`](../spec/plan/cpp-port-cutover.md) の 3 章) |
| `src/commands/` `src/main.cpp` | 実行ファイル `genius`: `serve`・`query`・`ingest`・`stats`・`feedback`・`outcome …`・`seats …`・`reembed`・`categorize`・`eval`・`mcp`・`migrate` (SQLite) と `migrate --postgres`・`migrate-data` (Node 版の DB を PostgreSQL へ移す)。使い方は `genius --help`。引数の読み方 (`parse_args`) は node:util の `parseArgs` と同じ |
| `tests/` | `check.hpp` (最小のテストの枠)、TS のテストを同名で移したもの (DB・マイグレーション・設定・catalog・`genius migrate`・domain・cards・categories・embedding)、Portus のテスト、Node 版との互換テスト |
| `fuzz/` | 外から届く入力を読む関数の fuzz の入口と見本。ctest の `fuzz_corpus_*` が見本を全部流す。libFuzzer での回し方は [`spec/feature/native-fuzz.md`](../spec/feature/native-fuzz.md) |

`gn.db.node_compat` は Node 版で 2 つの DB (全マイグレーション済み / 版 8 まで + 旧版の行) を作り、
C++ 版が作るスキーマが Node 版と `sqlite_master` の SQL の文面まで同じであること、Node 版の版 8 の DB を
C++ 版が行を失わずに 13 まで上げられることを確かめる。

`gn.config.url_compat` は `tests/config/url_cases.txt` の URL を Node 版 (WHATWG URL) と C++ 版の両方の検査に通し、
C++ 版が受けたものは Node 版と同じ文字列に正規化していること、Node 版が断ったものは C++ 版も断ることを確かめる。
C++ 版は設定に普通に書かれる形 (`scheme://host[:port][/path]`) だけを受け、WHATWG が書き換えて受ける形
(`127.1`・`0x7f.0.0.1`・`\`・`/../`・空の `?` など) は断る (`src/config/http_url.hpp`)。

`gn.readers.node_compat` は BOM・CRLF・改行文字・不正な UTF-8・見出しの正規表現の後戻り・frontmatter の数値と key の順・
UTF-16 とバイトで順の変わる名前・シンボリックリンク・同じ mtime、JSONL の癖 (BOM・\r だけの改行・壊れた行・Lictor の environment 記録) を含むディレクトリと、Memoria の偽の応答
(時差の無い時刻・夏時間の切り替わり・ページ送り・符号化の要る id・BOM・不正な UTF-8・HTTP エラー) を Node 版と C++ 版のリーダで読み、
文書の並び・mtimeMs・cursor (Tier 2 は budget を付けて読み進めた各回も)・タイトル・本文・metadata・エラー文を `JSON.stringify` の綴りまで比べる。
`gn.text.js_compat` は `Number(string)`・`String(number)` (乱数の double 2 万件を含む)・`JSON.parse` / `JSON.stringify`・`Date.parse` とローカル時刻の年月を
Node と突き合わせる (ローカル時刻があるので東京とニューヨークの 2 つの TZ で。`gn.readers.node_compat` はニューヨーク)。

`gn.distill.json_completion_compat` は LLM の出力の並び (囲みの前後の説明・括弧を含む説明・BOM・全角空白・壊れた JSON・スキーマの違反) を
Node 版と C++ 版の json-completion に渡し、取り出せた値・失敗の文面 (`SyntaxError(position N)` の位置まで)・頼み直しの system prompt を比べる。
`gn.distill.distillation_compat` は本物の DistillationService と LlmPublicCardGate を Node 版と C++ 版で動かし、用途ごとに決めた LLM の出力
(カードの検証の違反 30 通り余り・統合の判断・公開の確認) に対する LLM への依頼 (system prompt と本文のバイト列)・保存したカード (内容の digest の
source_ref まで)・置き換え・警告・結果か失敗の文面を比べる。
`gn.classify.classify_compat` は本物の TextLlmClassifier を Node 版と C++ 版で動かし、yes/no とラベル選びの依頼 (ラベルの並びは JS のオブジェクトの key の順)・判定・失敗の文面を比べる。

`gn.cards.node_compat` は `tests/cards/node_compat_cards.json` の入力 (全角空白・絵文字・制御文字・引用符を含む) から
Node 版が書いたカード・ベクトル・埋め込みキャッシュを C++ 版が読めること、同じ入力から C++ 版が書いた DB を
`gn.cards.node_compat.compare` が Node 版の DB と列の値 (BLOB はバイト) まで比べて同じであることを確かめる。

## 依存

| 依存 | 取得 | 用途 |
|---|---|---|
| [Portus](https://github.com/LUDIARS/Portus) `cpp/` | submodule `lib/portus` (`a1742e1`) | HTTP サーバ / ルータ・HTTP(S) クライアント・ログ・JSON |
| [Lorica](https://github.com/LUDIARS/Lorica) | submodule `lib/lorica` (commit `bf6e494` に固定、configure で照合) | 入力の課金・ハードニング・契約の実行時 (Celeritas が使う共有ライブラリ。Windows では `lorica_contracts.dll` を `genius.exe` の隣に置く) |
| [Celeritas](https://github.com/LUDIARS/Celeritas) | submodule `lib/celeritas` (`2405d56`) | サービスどうしの通信 (`src/wire/`) |
| [Lapilli](https://github.com/LUDIARS/Lapilli) `cpp/sqlite` | submodule `lib/lapilli` | SQLite の薄いラッパー |
| Lapilli `native/` (core・one_shot) | submodule `lib/lapilli` | 子プロセスの起動 (claude CLI)・モデルの役割名の解決。nlohmann_json 3.11.3 をハッシュ固定で取る (crypto と net は作らない) |
| SQLite 3.53.4 | `better-sqlite3-13.0.3.tgz` 同梱の amalgamation (SHA256 固定) | DB (Node 版と同じ実体・同じコンパイル定義) |
| sqlite-vec 0.1.9 | GitHub release の amalgamation (SHA256 固定) | `vec0`・`vec_distance_cosine` |
| OpenSSL 3 | システム | Portus の TLS・暗号 |
| libpq (PostgreSQL 16) | システム (`libpq-dev`) | `gn::pg` |

取得済みの SQLite / sqlite-vec を使うときは `-DFETCHCONTENT_SOURCE_DIR_SQLITE=<展開先>` /
`-DFETCHCONTENT_SOURCE_DIR_SQLITE_VEC=<展開先>` を渡す。

## ビルドとテスト

CMake 3.24 以上、C++23 のコンパイラ (Portus が要る。GCC 13 / Clang 18 / MSVC 19.4x)、OpenSSL 3 と libpq の開発パッケージ。

PostgreSQL に繋ぐテスト (`gn.pg.*`・`gn.commands.pg_migrate_command`・`gn.<モジュール>.pg_*`) は `GN_TEST_DATABASE_URL` のサーバ (PostgreSQL 16 以上 + pgvector) に
テストごとの使い捨てスキーマを作る。URL が無ければ「飛ばした」になる (`GN_REQUIRE_TEST_DATABASE=1` なら失敗)。

```sh
export GN_TEST_DATABASE_URL=postgres://genius:genius@127.0.0.1:5432/genius_test   # テスト専用の DB
```

```sh
git submodule update --init
npm ci --include=dev            # 互換テスト (gn.*.node_compat・gn.config.url_compat・gn.text.js_compat) に要る。無ければそのテストは作らない (configure がそう言う)
cmake -S native -B native/build -G Ninja -DCMAKE_BUILD_TYPE=Release -DGN_WARNINGS_AS_ERRORS=ON
cmake --build native/build
ctest --test-dir native/build --output-on-failure
```

Windows (MSVC) では Visual Studio の既定の generator でも Ninja でもよい。OpenSSL 3 と PostgreSQL の開発用の部品の場所が標準と違えば
`-DOPENSSL_ROOT_DIR=…`・`-DPostgreSQL_ROOT=…` で渡し、動かすときは両方の `bin` を PATH に足す。CI の `native (windows)` が
Windows Server 2025 + PostgreSQL 17 で同じことをする (Node 版との突き合わせだけは Linux の job で見る)。

本物のプロセスを起こす確認。日本語のフォルダと引数で、移行 → 埋め込み → サーバ → 検索 → MCP → Ctrl+C での停止まで通す。
Ollama は偽物で、外のサービスには繋がない。`GENIUS_DATABASE_URL` は空の試験用の DB に向ける (無ければ DB の要る所を飛ばす)。

```sh
GENIUS_DATABASE_URL=postgres://…/genius_smoke node native/tests/tools/process-smoke.mjs native/build/genius
```

変更したらサニタイザ付きでも通す (別のビルドディレクトリで)。

```sh
cmake -S native -B native/build-asan -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo \
  "-DCMAKE_C_FLAGS=-fsanitize=address,undefined -fno-omit-frame-pointer" \
  "-DCMAKE_CXX_FLAGS=-fsanitize=address,undefined -fno-omit-frame-pointer" \
  "-DCMAKE_EXE_LINKER_FLAGS=-fsanitize=address,undefined"
cmake -S native -B native/build-tsan -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo \
  -DCMAKE_C_FLAGS=-fsanitize=thread -DCMAKE_CXX_FLAGS=-fsanitize=thread -DCMAKE_EXE_LINKER_FLAGS=-fsanitize=thread
```

## 書き方

Portus の C++ 版に揃える: タブ、なぜを書く日本語の `//` コメント、1 ファイル 1 責務。
`src/a/b-c.ts` → `native/src/a/b_c.{hpp,cpp}`、名前空間 `gn::a`。テストは `tests/<モジュール>/<名前>_test.cpp`
(1 ファイル = 1 ctest、ケース名は移植元の TS テストと同じ文言)。Genius 自身のターゲットは `gn_target()` で
警告 (`-Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Wshadow`)・`lorica_harden_target`・
`lorica_deprecate_unsafe_apis` を付ける。
