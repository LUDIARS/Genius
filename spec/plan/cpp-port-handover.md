# C++ 移行の引き継ぎ書 (2026-12-15)

Genius の Node + TypeScript 版 (`src/`) を C++ (`native/`) へ移す作業の引き継ぎ。
計画の正本は [`cpp-port.md`](cpp-port.md)、C++ 版の構成とビルドは [`native/README.md`](../../native/README.md)。
この文書は「今どこまで済んでいて、次に何を、どの決まりで進めるか」をまとめる。

## 1. 今の状態

- main の最新は `9d3b53b` (PR #29 のマージ)。作業中で push されていないものは無い。
- **済んだ段**: W0・W1a〜c・W2a〜c・W3a〜c・W4a・PG-a〜c・W4b-1・W4b-2・W4b-3a・W4b-3b
  (中身は `cpp-port.md` 7 章の表の「(済)」の行)。
- **残りの段** (`cpp-port.md` 7 章の表の順):
  1. **W4b-4**: stats・query・services の DB を使う部分を PostgreSQL へ移す (次はここから)
  2. **W4c**: 行動ログからの outcome の案 (C++ 版だけ。Node 版には作らない)
  3. **W5**: HTTP API (`/ui/` を除く)・`/healthz` `/readyz`・CLI・MCP
  4. **W6**: 本番の切り替え (catalog の `command` を C++ に向ける、SQLite → PostgreSQL のデータ移行、本社の Windows での確認)
  5. **W7**: TS 版の撤去。**C++ 版が本番で動いた後** に限る (起動スモークと 1 日分の ingest が通ってから)
- ローカルの検証 (W4b-3b の時点): Release・ASan+UBSan・TSan で 93/93。CI は 5 ジョブとも緑
  (verify 22/24、native release/asan-ubsan/tsan)。

## 2. 次の段 W4b-4 の始め方

TS 側の対象 (合計で約 1100 行):

| TS | 内容 |
|---|---|
| `src/stats/stats-repository.ts` | 統計の集計 |
| `src/query/query-log-store.ts`・`create-query-log-store.ts` | query_log (保持期間の削除は `IngestQuestionHook` の `prune_query_log` の口がすでに待っている) |
| `src/query/query-service.ts`・`src/services/query-vector-port.ts` | 検索 (埋め込みはローカルの Ollama だけ) |
| `src/services/card-service.ts` | カードの service。C++ 版では `questions::QuestionCardPort` の実体にする |
| `src/services/distillation-card-gateway.ts` | 蒸留とカードの service のつなぎ |
| `src/services/categorize-backfill.ts`・`health-service.ts`・`question-queue-service.ts` | カテゴリの埋め戻し・health・キューの service |

テスト: `test/services/*`・`test/query-log.test.ts`・`test/performance/query-performance.test.ts` などを同名で移す。
終わりの条件 (計画書より): 蒸留のサービスを PostgreSQL のカードの service で組み、終わったセッションの末尾が discarded の
カードになるところまでを通しで見る (W4b-3a ではカードの保存を偽物にして確かめただけなので、ここで本物にする)。

## 3. 進め方の決まり

- **1 PR = 1 段**。ブランチを切って PR を出す (main への直接の push は禁止)。PR の本文は日本語。
- **CI が緑になったらマージしてよい** (本人の指示「マージそっちでやって」)。
  - マージの後は、作業ブランチを新しい main に戻してから次の段に入る。
- **報告は日本語**。報告の最後に「判断が必要なこと」を必ず書く (無ければ「今回はありません」)。
- **TS のテストは同じ名前で移す**。C++ 版で足したケースは、テストのファイルの中で「C++ 版で足したケース」と分けて書く。
- **Node 版との違い**:
  - 意図して変えた所は `cpp-port.md` 8 の 1 に「C++ 版で変えた所 (段の名前)」として書く。
  - SQLite に合わせた所も同じ場所に「SQLite に合わせる所 (段の名前)」として書く。
- **CLAUDE.md の規約**:
  - 1 ファイルに 1 責務。
  - エラーを握りつぶさない。無言でフォールバックしない (設定の不備は fail-fast)。
  - ポートを書き込まない (正本は Excubitor catalog)。
  - 実データをコミットしない。
  - センシティブなテキストを外部の embedding へ送らない。
- **外へ出す情報**:
  - 行動ログの本文は、ローカルの LLM と埋め込みだけで処理する。
  - DB のパスワードは `genius.config.json` に書かない (接続先は `GENIUS_DATABASE_URL`)。

## 4. 技術上の決まりと道具

- C++23、CMake。submodule は `lib/portus`・`lib/lorica`・`lib/lapilli`。警告はエラー (`-Werror`) なので、指示付き初期化子は全部の欄を書く。
- テストの枠は `native/tests/check.hpp`。
  - マクロ: `GN_TEST`・`GN_CHECK`・`GN_CHECK_EQ`・`GN_CHECK_THROWS`・`GN_CHECK_THROWS_WITH(式, 型, 含む文字列)`。ファイルの最後は `GN_TEST_MAIN()`。
  - 登録 (`native/tests/CMakeLists.txt`): `gn_add_test(モジュール 名前 ライブラリ...)`。PostgreSQL を使うテストは `gn_add_pg_test`。
- PostgreSQL のテスト:
  - `GN_TEST_DATABASE_URL=postgres://genius:genius@127.0.0.1:5432/genius_test` を設定する。テストごとに使い捨てのスキーマを作る。
  - サーバが落ちていたら `pg_ctlcluster 16 main start` で立ち上げる (クラウドの環境の場合)。
  - 枠は `tests/pg_migrated_session.hpp` (1 本の Session) と `tests/ingest/pg_ingest_harness.hpp` (ingest 用)。
- `gn::pg`:
  - `Session(pool)` は 1 本の接続を持つ。入れ子にできる transaction は SAVEPOINT で実現している。
  - 別々のスレッドから呼ばれる store は、呼び出しごとに pool から接続を借りる (ingest・Elegantia の outbox がこの形)。
  - 1 つの問い合わせに渡せる値は **64 個まで** (Portus の `db_max_params`)。id の一覧は `IN ($1..$n)` ではなく、`pg::Params::text_array` と `= ANY($1::text[])` で渡す。
  - SQLite 版の文字列の並び (バイト順) に合わせるときは `COLLATE "C"` を付ける。
- PostgreSQL のスキーマの版:
  - 13 は SQLite 版 v13 と同じ形の基準。
  - 14〜17 は PostgreSQL 版だけ (書き込み版・挿入順・小数の mtime)。
  - 新しい版は `native/src/pg/migrations/` に 1 本 = 1 ファイルで足し、`migrations.cpp` に登録する。テストの `migrate_test`・`pg_migrate_command_test` の期待値も直す。
- **CI のコンパイラは GCC 15** (ubuntu-latest)。クラウドの手元は GCC 13 しか無い。
  - GCC 15 の TSan のビルドは、テストの中の一時的な vector (`GN_CHECK(x == std::vector<...>{...})` や、引数に `{}` で渡す vector) に対して、誤った `-Wfree-nonheap-object` を出すことがある。
  - **出たら、その一時的な値を名前の付いた変数に出す** (PR #27・#29 で同じ直し方)。手元では再現しないので、CI で確かめる。
- DB の口: W4b-3 の中継・掃除・取り込みの後の処理は、DB を使う所を `std::function` の口で受け取る。実際の配線 (どの接続で読み書きするか) は W6 で書く。
- ローカルで回すビルド: `native/build` (Release)・`native/build-address` (ASan+UBSan)・`native/build-thread` (TSan)。変更したら 3 つとも通す。

## 5. 決まったことの要点 (詳細は `cpp-port.md` の「決まったこと」の表と 8 章)

- **DB**: PostgreSQL に移す (pgvector)。置き場所はどこでもよいが、MELPOT のものは MELPOT PC に置く。
- **LLM**: Nexus 経由で呼ぶ。個人で蒸留するならサブスク (claude CLI のログイン) でよい。
- **UI と hook**:
  - UI は移さない。
  - harness の hook は Node のまま残す。
- **outcome**:
  - 確かめ方は行動ログ (Memoria のライフログ) を元にする。読める行動ログは全部読み、処理はローカルだけで行う。
  - 実装は C++ 版だけ (W4c)。
  - 確定の入口は Discord に限らない API `GET/POST /api/clone/outcome-proposals`。外へ転送してよいのは種類・件数・期間と verdict・確からしさだけ。
  - 既定値は 14 日・上位 30 件・類似度 0.35・確からしさの下限なし。
- **Node 版**: 新しい機能は足さない。撤去 (W7) は C++ 版が本番で動いてから行う。
- **その他**:
  - Windows での確認は、本人が後で実機で行う。
  - Memoria の notes は、Tabula が local モードのときだけ読む。
  - catalog の port に先頭の 0 があれば断る。

## 6. 本人の判断を待っていること

今は無い (W4b-3b の報告の時点)。
