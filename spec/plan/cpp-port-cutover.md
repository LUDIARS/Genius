# C++ 版への切り替え (W6) と TS 版の撤去 (W7) の手順 (案)

status: 案 (2026-12-24)。移行の道具は作った。切り替えと本番のデータの移行はまだ何も実行していない。本番のサービス・データ・設定に触る作業なので、**始める前に本人の返事をもらう**。
計画は [`cpp-port.md`](cpp-port.md)、今の状態は [`cpp-port-handover.md`](cpp-port-handover.md)。

## 1. 始める前に揃っているもの・いないもの

| もの | 状態 |
|---|---|
| サーバ・CLI・MCP・取り込みの C++ 版 | 済み (W5c まで)。CI で Linux の Release・ASan+UBSan・TSan と、Windows の Release を通している |
| Windows でのビルドとテスト | クラウドの Windows Server 2025 (MSVC、PostgreSQL 17) の CI で通している。本社の PC では **まだ** |
| 本物の相手との通し (Ollama・claude CLI・Memoria・Concordia・Elegantia) | **まだ**。テストは偽物で行っている |
| 本物の件数での検索の速さ | **まだ** (`gn.query.pg_query_performance` は本物の Ollama が要る) |
| SQLite → PostgreSQL のデータの移行の道具 | 済み (`genius migrate-data`、3 章)。本番のデータではまだ試していない |
| 本社の PostgreSQL 16 以上 + pgvector | **要確認** |

## 2. 決めてもらうこと

1. 本番の DB の写しで試してよいか (4 章の 5・6)。写しを取るだけでも本番のデータに触るので、別に聞く。
2. DB の置き場所: 本社 PC の PostgreSQL でよいか、既にある PostgreSQL に Genius 用の DB を足すか。
3. 切り替えの日時 (止まるのは移行の間だけ。取り込みの時刻を避ける)。
4. 撤去 (W7) は、切り替えの後に 1 日分の取り込みが通ってから。日を置くかどうか。

## 3. データの移行の道具

`GENIUS_DATABASE_URL=… genius migrate-data --from <genius.db>` (`native/src/data_migration/`・`commands/migrate_data_command`)。
読む側は W1 で移した SQLite の実装、書く側は `gn::pg`。

- 元の DB は読み取り専用で開く。版が 13 でない・列が違う・知らない表がある場合は、先の DB に触る前に止める
  (版が古ければ先に Node 版の `npm run migrate` で上げる)。
- 先の DB に全マイグレーションを当て、カテゴリ以外のどれかの表に 1 行でもあれば止める (二度流して混ざるのを防ぐ)。
- 全部の表を 1 つの transaction で移す。途中で失敗したらデータは何も残らない (当てたマイグレーションは残る)。その間、先の表には他から書けない。
- 順は外部キーの親から: カテゴリ → カード → 改訂 → ベクトル → 埋め込みのモデルと記憶 → 取り込みの位置・run・失敗 → 質問・根拠・回答 → 評価 →
  outcome・配信の記録 → 席の提案・席 → Elegantia の outbox → 検索の記録 (`table_specs.cpp`)。
- カテゴリの初期の語彙はマイグレーションが入れるので、元の DB の表で置き換える (人が足した・消したものに合わせる)。
- 挿入の順に意味のある表 (改訂・評価・質問の根拠) は、元の `rowid` の順に入れて `seq` を揃える。
- 終わりの記録が無い run は、そのまま移して件数だけ出す (`unfinishedRuns`。起動時に片付ける処理は Node 版にも C++ 版にも無い)。
- 全部を入れ終えてから、**全部の表**の件数と 1 行ごとの sha256 を両側で比べる (数とベクトルはビットまで、挿入の順のある表は順番も)。
  違えば取り消して非 0 で終わる。
- PostgreSQL がそのまま持てない値 (NUL を含む文・整数の列の小数・思わぬ型) と、1 つの値が大きすぎて送れないもの (1 MiB を超える綴り) は、
  直さずに表・列・何行目かを出して止める。
- 出力は 1 行の JSON で、表の名前と件数だけ (本文・接続先は出さない)。
- 合成した 2 万枚 (カード・ベクトル・埋め込みの記憶) と検索の記録 10 万行で、クラウドの環境では約 14 秒だった。

テスト:

- `gn.data_migration.node_compat`: 本物の Node 版の service と repository が 19 の表の全部に行を入れた DB を移し、検索・重複・一覧・書き出し・改訂・
  カテゴリ・統計・質問・評価・outcome・席・取り込みの記録・outbox・検索の記録・埋め込みの記憶の読み出しが Node 版の答えと同じになること。
- `gn.data_migration.pg_data_migration`: 断り方・取り消し・大きな値の区切り・順番。`gn.data_migration.row_encoding`: 比べるバイト列の形。

## 4. 本社での確認 (本番には触らない)

別のフォルダに clone し、試験用の DB と空いているポートで動かす。1〜4 は合成データだけで行う。
**5 と 6 は本番の DB の写しを使うので、始める前に別に返事をもらう。**

1. ビルド: MSVC (C++23)・CMake・OpenSSL 3・libpq。`cmake -S native -B native/build -DGN_WARNINGS_AS_ERRORS=ON` → ビルド → `ctest`。
   2〜4 の大半は `node native/tests/tools/process-smoke.mjs <genius.exe>` が続けて確かめる (Ollama は偽物、DB は空の試験用)。
2. 日本語: `genius query "日本語"` の引数と出力、日本語を含むフォルダの `genius.config.json`。
3. 起動: `GENIUS_DATABASE_URL` を試験用の DB に向けて `genius migrate --postgres` → `genius serve`。`/healthz` と `/readyz` が 200。
4. 止め方: Ctrl+C と、Excubitor が使う止め方で、`[shutdown]` の行を出して終わる。
5. (返事をもらってから) 本番の DB の **写し** を移行の道具に通し、件数の比較が合うこと、同じ検索が Node 版と同じカードを返すこと、検索の速さ。
6. (返事をもらってから) 写しの上で Tier 1 の取り込みを 1 回。通知 (Concordia)・登録 (Elegantia) は試験の設定では無効にする (二重に送らない)。

## 5. 切り替え

1. 取り込みが走っていないことを確かめ、Node 版を止める。
2. `data/genius.db` (と `-wal`・`-shm`) を別の場所へ写す。これが戻すときの元になる。
3. `genius migrate-data --from data/genius.db`。終わりのコードが 0 でなければここでやめて Node 版を起動し直す
   (先の DB にデータは残らないので、直してからもう一度流せる)。
4. `GENIUS_DATABASE_URL` をサービスと、コマンドを直接使う環境に渡す。パスワードは設定ファイルにも catalog にも書かない (Excubitor の秘密の渡し方か
   `pgpass`)。
5. `excubitor.catalog.yaml`: `command` を C++ の実行ファイル + `serve` にする (`runtime: node` は他のリポの慣行どおりそのまま)。`viewer` は外す
   (画面は移していない)。`health` と `port` はそのまま。
6. 起動して `/readyz`、`genius stats` の件数、検索を 1 件、確かめる。
7. 呼んでいる側を差し替える (下の表)。
8. 1 日分の取り込み (Tier 1 と夜の Tier 2) が `completed` か `completed-with-errors` で終わることを見る。

| 呼んでいる側 | 今 | 切り替えの後 |
|---|---|---|
| 毎朝の取り込み (Concordia の Timer Delegation) | `node dist/cli.js ingest` | `genius ingest` |
| 夜の Tier 2 | `npm run ingest:tier2-nightly` | `genius ingest --sources claude-jsonl,codex-jsonl --tier2` |
| MCP のクライアントの設定 | `node <repo>/dist/mcp/server.js` | `genius mcp` (作業フォルダは `genius.config.json` のある所) |
| 手で使う CLI | `node dist/cli.js …` | `genius …` |
| hook (`hooks/*.mjs`) | HTTP で繋ぐ | そのまま (7 章の注意を参照) |

設定ファイル (`genius.config.json`) と `prompts/distill.md` は同じものを使う。行動ログの節 `outcome.lifelog` は Node 版が断るので、
**Node 版へ戻さないと決めてから** 足す。

## 6. 戻し方

切り替えの後に困ったら、C++ 版を止め、catalog の `command` を戻し、Node 版を起動する。`data/genius.db` は切り替えの時点のまま残っているので、
その後に増えたカード・評価・回答だけが無い (取り込みは位置の記録から続きを読み直すので、多くは戻る。人の書いた回答と評価は戻らない)。
`outcome.lifelog` を足していたら消す。

## 7. TS 版の撤去 (W7)

切り替えの後、起動と 1 日分の取り込みが通ってから。1 つの PR にする。

- 消すもの: `src/`・`test/`・`ui/`・npm の依存・`dist/` を前提にした npm の script・CI の `verify`。
- 残すもの: `hooks/` (Node のまま)、`prompts/`、`spec/`、`native/`。
- **hook は `dist/config/load-config.js` を読んでいる** (`GENIUS_BASE_URL` が無いとき)。先に、環境変数だけで動く形か、`genius.config.json` の
  `port` だけを読む小さな読み方に直す。
- 突き合わせのテスト (`native/tests/tools/*.ts`) は本物の Node 版を動かしている。撤去の前に出力を固定の値としてリポに入れ、テストはそれを読む形にする。
- SQLite の実装 (`native/src/db/` と SQLite 版の repository) は、移行の道具が要らなくなった時点で消す。`genius migrate` は PostgreSQL を既定にする。
- README・`spec/setup/*`・`spec/interface/api.md` の `node dist/…` を書き換える。
