# C++ 移行の引き継ぎ書 (2026-12-24)

Genius の Node + TypeScript 版 (`src/`) を C++ (`native/`) へ移す作業の引き継ぎ。
計画の正本は [`cpp-port.md`](cpp-port.md)、C++ 版の構成とビルドは [`native/README.md`](../../native/README.md)。
この文書は「今どこまで済んでいて、次に何を、どの決まりで進めるか」をまとめる。

## 1. 今の状態

- 作業中で push されていないものは無い。各段は main に入っている (`git log` で確かめる)。
- **済んだ段**: W0・W1a〜c・W2a〜c・W3a〜c・W4a・PG-a〜c・W4b-1・W4b-2・W4b-3a・W4b-3b・W4b-4・W4c・W5a
  (中身は `cpp-port.md` 7 章の表の「(済)」の行)。
- **残りの段** (`cpp-port.md` 7 章の表の順):
  1. **W5b**: HTTP の通信の層・service の組み立て・`genius serve`・CLI (次はここから)、**W5c**: MCP (stdio)
  2. **W6**: 本番の切り替え (catalog の `command` を C++ に向ける、SQLite → PostgreSQL のデータ移行、本社の Windows での確認)
  3. **W7**: TS 版の撤去。**C++ 版が本番で動いた後** に限る (起動スモークと 1 日分の ingest が通ってから)
- 検証: CI の Release・ASan+UBSan・TSan を通してから main に入れている (`gn.query.pg_query_performance` は本物の Ollama が要るので
  `GENIUS_TEST_OLLAMA=1` のときだけ動く。CI では飛ばす)。

## 2. 次の段 W5b・W5c の始め方

HTTP の経路は W5a で済んでいる: `api::ApiApp::handle(ApiRequest)` が Node 版の `createApp` に当たり、ソケットを開かずに動く。W5b では
`api::ApiServices` (`src/api/services.hpp` の口) に本物の service をつなぎ、Portus の `HttpServer` から `ApiApp` を呼ぶ。

移す元は `src/cli.ts`・`src/commands/*`・`src/client/*`・`src/mcp/*`・`src/runtime/*`・`src/server.ts`・`src/eval/*`、テストは
`test/api/*`・`test/runtime/*` と CLI・client・MCP・eval のもの。正解は Node 版の応答 (golden) で、比べ方は `cpp-port.md` 4.6 と 6 章。

Node 版に無い CLI も W5b で足す (`spec/feature/outcome-lifelog.md` §6・§7): `genius outcome propose|proposals|confirm|correct|reject`。

中身は `outcome/outcome_proposal_service` (照会・確定・当たり具合) と `outcome/lifelog/create_outcome_proposer` (案づくり)。ingest の後の処理への
配線は `IngestQuestionHookOptions::outcome_proposals` と `OutcomeFollowupRelayWiring::proposals`。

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
  - 実装は C++ 版だけ (W4c で済み)。設定の節 `outcome.lifelog` は Node 版が断るので、Node 版を止めてから書く。
  - 確定の入口は Discord に限らない API `GET/POST /api/clone/outcome-proposals`。外へ転送してよいのは種類・件数・期間と verdict・確からしさだけ。
  - 既定値は 14 日・上位 30 件・類似度 0.35・確からしさの下限なし。
- **Node 版**: 新しい機能は足さない。撤去 (W7) は C++ 版が本番で動いてから行う。
- **その他**:
  - Windows での確認は、本人が後で実機で行う。
  - Memoria の notes は、Tabula が local モードのときだけ読む。
  - catalog の port に先頭の 0 があれば断る。

## 6. 本人の判断を待っていること

今は無い (W4c の時点)。W6 の切り替えとデータの移行、W7 の撤去は、始める前に本人に聞く。
