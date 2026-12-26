# C++ 移行の引き継ぎ書 (2026-12-24)

Genius の Node + TypeScript 版 (`src/`) を C++ (`native/`) へ移す作業の引き継ぎ。
計画の正本は [`cpp-port.md`](cpp-port.md)、C++ 版の構成とビルドは [`native/README.md`](../../native/README.md)。
この文書は「今どこまで済んでいて、次に何を、どの決まりで進めるか」をまとめる。

## 1. 今の状態

- 作業中で push されていないものは無い。各段は main に入っている (`git log` で確かめる)。
- **済んだ段**: W0・W1a〜c・W2a〜c・W3a〜c・W4a・PG-a〜c・W4b-1・W4b-2・W4b-3a・W4b-3b・W4b-4・W4c・W5a・W5b・W5c
  (中身は `cpp-port.md` 7 章の表の「(済)」の行)。
- **W6 の準備** (2026-12-24 に本人の返事をもらって始めた。本番のサービスとデータには触らない): データの移行の道具 `genius migrate-data` は済み。
  残りは本社の Windows でのビルドと、合成データでの動作の確認 (`cpp-port-cutover.md` 4 章の 1〜4)。
- **残りの段** (`cpp-port.md` 7 章の表の順。どちらも本人の返事をもらってから始める):
  1. **W6**: 本番の切り替え (catalog の `command` を C++ に向ける、本番のデータの移行)。本番の DB の写しで試すことも含む
  2. **W7**: TS 版の撤去。**C++ 版が本番で動いた後** に限る (起動スモークと 1 日分の ingest が通ってから)
- 検証: CI の Linux の Release・ASan+UBSan・TSan と Windows (MSVC) の Release を通してから main に入れている (`gn.query.pg_query_performance` は本物の Ollama が要るので
  `GENIUS_TEST_OLLAMA=1` のときだけ動く。CI では飛ばす)。

## 2. 次の段 W6 の始め方

準備と手順は [`cpp-port-cutover.md`](cpp-port-cutover.md) (切り替え・データの移行・戻し方・TS 版の撤去)。**本番に触る作業なので、始める前に本人に聞く。**

コードの入口: サーバの組み立ては `runtime::GeniusRuntime` (設定 → マイグレーション → モデルの確認 → service → 取り込み)、`genius serve` は
`commands/serve_command`、データの移行は `data_migration/` (移す表と列の一覧は `table_specs.cpp`)、CLI の振り分けは `commands/cli`、MCP は `commands/mcp_command` と `mcp/`。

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

- C++23、CMake。submodule は `lib/portus`・`lib/lorica`・`lib/lapilli`・`lib/celeritas`。警告はエラー (`-Werror`) なので、指示付き初期化子は全部の欄を書く。
- テストの枠は `native/tests/check.hpp`。
  - マクロ: `GN_TEST`・`GN_CHECK`・`GN_CHECK_EQ`・`GN_CHECK_THROWS`・`GN_CHECK_THROWS_WITH(式, 型, 含む文字列)`。ファイルの最後は `GN_TEST_MAIN()`。
  - 登録 (`native/tests/CMakeLists.txt`): `gn_add_test(モジュール 名前 ライブラリ...)`。PostgreSQL を使うテストは `gn_add_pg_test`。
- PostgreSQL のテスト:
  - `GN_TEST_DATABASE_URL=postgres://genius:genius@127.0.0.1:5432/genius_test` を設定する。テストごとに使い捨てのスキーマを作る。
  - サーバが落ちていたら `pg_ctlcluster 16 main start` で立ち上げる (クラウドの環境の場合)。
  - 枠は `tests/pg_migrated_session.hpp` (1 本の Session) と `tests/ingest/pg_ingest_harness.hpp` (ingest 用)。
- `gn::pg`:
  - `Session(pool)` は 1 本の接続を持つ。入れ子にできる transaction は SAVEPOINT で実現している。
  - 別々のスレッドから呼ばれる store と service は、呼び出しごとに pool から接続を借りる (ingest・Elegantia の outbox・`services/` がこの形)。
    LLM や埋め込みを待つ間は接続を返しておく (pool の上限は 4 本)。
  - clone_cards を書くと書き込み版 (`genius_write_versions`) の行を transaction の終わりまで押さえる。1 つの transaction で複数のカードを
    書くときは、先に既にあるカードの行を `FOR UPDATE` で押さえてから足す (逆の順だと評価のアーカイブと待ち合う)。
  - 1 回の結果は 1024 行・16 MiB まで。増え続ける表はページに分けて読む。
  - 1 つの問い合わせに渡せる値は **64 個まで** (Portus の `db_max_params`)。id の一覧は `IN ($1..$n)` ではなく、`pg::Params::text_array` と `= ANY($1::text[])` で渡す。
  - SQLite 版の文字列の並び (バイト順) に合わせるときは `COLLATE "C"` を付ける。
- PostgreSQL のスキーマの版:
  - 13 は SQLite 版 v13 と同じ形の基準。
  - 14〜18 は PostgreSQL 版だけ (書き込み版・挿入順・小数の mtime・行動ログからの案)。
  - 新しい版は `native/src/pg/migrations/` に 1 本 = 1 ファイルで足し、`migrations.cpp` に登録する。テストの `migrate_test`・`pg_migrate_command_test` の期待値も直す。
- **CI のコンパイラは GCC 15** (ubuntu-latest)。クラウドの手元は GCC 13 しか無い。
  - GCC 15 の TSan のビルドは、テストの中の一時的な vector (`GN_CHECK(x == std::vector<...>{...})` や、引数に `{}` で渡す vector) に対して、誤った `-Wfree-nonheap-object` を出すことがある。
  - **出たら、その一時的な値を名前の付いた変数に出す** (PR #27・#29 で同じ直し方)。手元では再現しないので、CI で確かめる。
- DB の口: W4b-3 の中継・掃除・取り込みの後の処理は、DB を使う所を `std::function` の口で受け取る。配線は `runtime/post_ingest_pipeline` と `runtime/followup_relay_wiring`。
- ローカルで回すビルド: `native/build` (Release)・`native/build-address` (ASan+UBSan)・`native/build-thread` (TSan)。変更したら 3 つとも通す。

## 5. 決まったことの要点 (詳細は `cpp-port.md` の「決まったこと」の表と 8 章)

- **DB**: PostgreSQL に移す (pgvector)。置き場所はどこでもよいが、MELPOT のものは MELPOT PC に置く。
- **LLM**: Nexus 経由で呼ぶ。個人で蒸留するならサブスク (claude CLI のログイン) でよい。
- **UI と hook**:
  - UI は移さない。
  - harness の hook は Node のまま残す。
- **outcome**:
  - 確かめ方は行動ログ (Memoria のライフログ) を元にする。読める行動ログは全部読み、処理はローカルだけで行う。
  - 実装は C++ 版だけ (W4c で済み)。設定の節 `outcome.lifelog` は Node 版が断るので、Node 版を止めてから書く。
  - 確定の入口は Discord に限らない API `GET/POST /api/clone/outcome-proposals`。外へ転送してよいのは種類・件数・期間と verdict・確からしさだけ。
  - 既定値は 14 日・上位 30 件・類似度 0.35・確からしさの下限なし。
- **Node 版**: 新しい機能は足さない。撤去 (W7) は C++ 版が本番で動いてから行う。
- **その他**:
  - Windows は CI (`native (windows)`) でビルド・テスト・本物のプロセスの確認まで見る。本社の実機での確認は別に行う。
  - Memoria の notes は、Tabula が local モードのときだけ読む。
  - catalog の port に先頭の 0 があれば断る。

## 6. 本人の判断を待っていること

本番の DB の写しで移行を試してよいか、W6 (本番の切り替えとデータの移行) をいつ行うか、W7 (TS 版の撤去) をいつ行うか。
