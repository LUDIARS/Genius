# C++ 版への切り替え (W6) と TS 版の撤去 (W7) の手順 (案)

status: 案 (2026-12-24)。まだ何も実行していない。本番のサービス・データ・設定に触る作業なので、**始める前に本人の返事をもらう**。
計画は [`cpp-port.md`](cpp-port.md)、今の状態は [`cpp-port-handover.md`](cpp-port-handover.md)。

## 1. 始める前に揃っているもの・いないもの

| もの | 状態 |
|---|---|
| サーバ・CLI・MCP・取り込みの C++ 版 | 済み (W5c まで)。クラウドの Linux で CI の Release・ASan+UBSan・TSan を通している |
| 本社の Windows でのビルドとテスト | **まだ**。MSVC でビルドしたことが無い |
| 本物の相手との通し (Ollama・claude CLI・Memoria・Concordia・Elegantia) | **まだ**。テストは偽物で行っている |
| 本物の件数での検索の速さ | **まだ** (`gn.query.pg_query_performance` は本物の Ollama が要る) |
| SQLite → PostgreSQL のデータの移行の道具 | **まだ作っていない** (3 章の案)。W6 の最初に作る |
| 本社の PostgreSQL 16 以上 + pgvector | **要確認** |

## 2. 決めてもらうこと

1. W6 を始めてよいか (移行の道具を作る → 本社で試す → 切り替える、の順)。
2. DB の置き場所: 本社 PC の PostgreSQL でよいか、既にある PostgreSQL に Genius 用の DB を足すか。
3. 切り替えの日時 (止まるのは移行の間だけ。取り込みの時刻を避ける)。
4. 撤去 (W7) は、切り替えの後に 1 日分の取り込みが通ってから。日を置くかどうか。

## 3. データの移行の道具 (案)

`genius migrate-data --from <genius.db>`。読む側は W1 で移した SQLite の実装、書く側は `gn::pg`。

- 元の DB は読み取り専用で開く。版が 13 でなければ止める (先に Node 版の `npm run migrate` で上げる)。
- 先の DB に全マイグレーションを当て、カードが 1 枚でもあれば止める (二度流して混ざるのを防ぐ)。
- 全部の表を 1 つの transaction で移す。途中で失敗したら何も残らない。
- 順は外部キーの親から: カテゴリ → カード → 改訂 → ベクトル → 埋め込みのモデルと記憶 → 取り込みの位置・run・失敗 → 質問・根拠・回答 → 評価 →
  outcome・配信の記録 → 席の提案・席 → Elegantia の outbox → 検索の記録。
- カテゴリの初期の語彙はマイグレーションが入れるので、元の DB の表で置き換える (人が足した・消したものに合わせる)。
- 挿入の順に意味のある表 (改訂・評価・質問の根拠) は、元の `rowid` の順に入れて `seq` を揃える。
- 走りかけのまま残っている (`running`) run は、そのまま移して件数だけ出す (起動時に片付ける処理は Node 版にも C++ 版にも無い)。
- 終わったら表ごとの件数と、カード・ベクトルの内容の digest を両側で比べ、違えば取り消して非 0 で終わる。
- 出力は表の名前と件数だけ (本文・接続先は出さない)。

テストは `native/tests/tools/make-node-db.ts` で Node 版が作った DB を移し、同じ検索・統計・質問の一覧が両方で同じになることを見る。

## 4. 本社での確認 (本番には触らない)

別のフォルダに clone し、試験用の DB と空いているポートで動かす。

1. ビルド: MSVC (C++23)・CMake・OpenSSL 3・libpq。`cmake -S native -B native/build -DGN_WARNINGS_AS_ERRORS=ON` → ビルド → `ctest`。
2. 日本語: `genius query "日本語"` の引数と出力、日本語を含むフォルダの `genius.config.json`。
3. 起動: `GENIUS_DATABASE_URL` を試験用の DB に向けて `genius migrate --postgres` → `genius serve`。`/healthz` と `/readyz` が 200。
4. 止め方: Ctrl+C と、Excubitor が使う止め方で、`[shutdown]` の行を出して終わる。
5. 本番の DB の **写し** を移行の道具に通し、件数の比較が合うこと、同じ検索が Node 版と同じカードを返すこと、検索の速さ。
6. 写しの上で Tier 1 の取り込みを 1 回。通知 (Concordia)・登録 (Elegantia) は試験の設定では無効にする (二重に送らない)。

## 5. 切り替え

1. 取り込みが走っていないことを確かめ、Node 版を止める。
2. `data/genius.db` (と `-wal`・`-shm`) を別の場所へ写す。これが戻すときの元になる。
3. `genius migrate-data --from data/genius.db`。件数の比較が合わなければここでやめて Node 版を起動し直す。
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
