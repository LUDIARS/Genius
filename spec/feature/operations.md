# Genius 運用化設計 — 人間判断の自動化と棚卸し WebUI

status: draft (2026-07-30 neco 方針決定の反映)
親設計: `spec/feature/clone-db.md` (approved)

## 0. 背景と決定事項

運用化にあたり「人間の判断が必要な処理」7 項目について neco が方針を決定した
(2026-07-30)。本 spec はその決定を実装可能な設計に落とす。

| # | 処理 | 決定 |
|---|---|---|
| 1 | sensitive/public の最終判定 | LLM に委任。投機的実行スタイル (間違っていたら後から修正) |
| 2 | 蒸留 backend の選択 | 現状維持 (Claude/Codex = `claude-cli` 既定のまま) |
| 3 | サービス起動・再起動の判断 | LLM 判断。判断材料を**カテゴリーベースのカード**として供給 |
| 4 | ingest 失敗のトリアージ | エラーを気付く形で出し、LLM 判断でフォールバック |
| 5 | Tier 2 の budget | 全部 (budget 上限なし) |
| 6 | harness hook の配線 / 注入判断 | LLM 判断。使用時に **LLM がカテゴリーを渡してくる** |
| 7 | カードの棚卸し (supersede・整理) | WebUI で人間ができるようにする |

### 決定の解釈 (投機的実行 — 誤りがあれば修正する)

- **#3 と #6 の「カテゴリーベースのカード」**: カードに `category` 属性を追加し、
  検索側 (セッションの LLM・運用エージェント) がクエリ時にカテゴリーを明示して
  引く方式と解釈する。#3 はライフサイクル判断の知見を `ops-lifecycle` カテゴリーの
  カードとして蓄積し、再起動を判断する LLM がそのカテゴリーを照会する。
  #6 は「どのセッションに何を注入するか」を人間が配線設計するのではなく、
  各セッションの LLM が自分のタスクのカテゴリーを渡して能動的に引く。
- **#5 の「全部」**: Tier 2 (Claude/Codex 生 JSONL) は budget 制限なしで全未読
  ファイルを対象にする、と解釈する。増分カーソルがあるため定常運用では実質差分のみ。

## 1. カテゴリーベースのカード (#3, #6)

### 1.1 スキーマ

- `clone_cards` に `category TEXT NULL` を追加する (migration)。
  `spec/data/schema.md` の `clone_cards` 列表にも同時に追記する (スキーマ正本は
  spec 側にもあるため、片側だけ更新しない)。
- カテゴリーは**統制語彙**とし、**実行時の正本はテーブル `card_categories`**
  (`name PRIMARY KEY, description, created_at`)。初期セットは migration で seed し、
  蒸留プロンプト (`prompts/distill.md`) に埋め込む語彙リストは起動時に
  `card_categories` から生成する (プロンプトへ語彙をベタ書きして 2 つの正本を
  作らない — 追加カテゴリーがプロンプトに反映されず蒸留が旧語彙のままになる)。
  初期セット:
  - `impl-design` — 実装・設計判断
  - `review` — レビュー観点・指摘基準
  - `ops-lifecycle` — サービス起動・再起動・デプロイ判断 (#3)
  - `delegation` — Codex/Claude 委託の切り方・検証
  - `writing` — 記事・文体・対外表現
  - `data-privacy` — 秘匿・レダクション・公開可否
  - `workflow` — ブランチ/PR/worktree 等の作業手順
  - `general` — 上記に収まらないもの (既定)
- 統制外の値は保存時に reject (無言で general に落とさない — fail-fast 規約)。
- カテゴリーの追加は API (`POST /api/clone/categories`) と WebUI から可能。

### 1.2 付与

- 蒸留時: distiller の出力 schema に `category` を追加し、LLM が統制語彙から
  1 つ選ぶ。判定不能は `general`。
- 既存カード ~3,700 枚: 再蒸留はせず、本文 (situation+judgment) を安価モデルで
  分類する backfill バッチ `node dist/cli.js categorize --missing` を用意する。
  埋め込みは変更しないため再 embedding は不要。

### 1.3 検索

- `POST /api/clone/query` / `POST /api/clone/query-batch` に `categories?: string[]`
  を追加 (OR フィルタ)。未指定は従来どおり全カテゴリー。統制外の値は 400
  (query 側も無言で無視しない)。
- MCP tool `genius_query` に同引数を追加。セッションの LLM が自分のタスクの
  カテゴリーを渡す — これが #6 の主経路。
- `hooks/genius-supply.mjs` は stdin JSON (`{"prompt": "...", "categories": [...]}`)
  も受け付ける (従来のプレーンテキスト prompt は後方互換で維持)。
- `/api/clone/cards` 一覧・`/api/clone/export` にも `category` フィルタを追加。
- 上記の追加引数は `spec/interface/api.md` の一覧にも反映する。

### 1.4 #3 (ライフサイクル判断) の運用

- 再起動・起動の可否判断は従来どおり実行主体 (Excubitor / セッション) 側にあるが、
  判断材料として `ops-lifecycle` カテゴリーを照会する運用にする。
- 共有インフラの lifecycle 操作ルール (Concordia claim/release、本体フォルダ起動)
  は変更しない。Genius はあくまで判断カードの供給側。

## 2. sensitive/public ゲートの投機的実行 (#1)

- 現行実装 (蒸留時 LLM 分類 + 安価モデルの二重チェック + 疑わしきは sensitive)
  を**最終判定**とし、人間レビューを運用フローから外す。
- 誤分類の修正は事後修正で行う: WebUI (§5) と既存 `PATCH /api/clone/cards/:id`
  による visibility 変更。
- 昇格 (sensitive→public) 時のみ二重チェック (`LlmPublicCardGate`) を再実行する。
  **これは新規実装**である: 現行の `PATCH` は `CardRepository.preparePatch` で
  visibility をそのまま書き換えるだけで、gate は蒸留経路
  (`DistillationService`) からしか呼ばれていない。つまり今は API/WebUI から
  無検査で public 昇格できる。gate が sensitive と判定した場合は昇格を
  **拒否して 4xx を返す** (降格の無言実行はしない — 呼び出し側が結果を
  誤解しないため)。降格 (public→sensitive) は gate を通さず常に許可。
- 変更履歴が追えるよう、`PATCH` での象限変更は `clone_card_revisions`
  (id, card_id, changed_fields JSON, changed_by, changed_at) に記録する。
  `changed_by` は認証がないため呼び出し元識別子 (`ui` / `api` / `cli`) を入れる。
  カード本文の差分は保持しない (revisions 経由でセンシティブ本文が増殖しないため、
  変更された**列名**のみ記録する)。

## 3. 蒸留 backend (#2)

- 変更なし。`claude-cli` 既定を維持し、`ollama` への手動切替設計もそのまま残す。
- README の「外部送信できない素材は事前に ollama へ」の注意書きは維持する
  (運用者向けの注意であり、自動化しない)。

## 4. ingest 失敗の可視化と LLM フォールバック (#4)

現状の問題: 2026-07-20 の run が channel-archives の 1 文書で `run-failed` になり、
以後 10 日間誰も気付かず ingest が止まっていた。

- **ソース単位の隔離**: 1 文書の処理失敗で run 全体を fail させない。文書単位で
  エラーを記録して続行し、run 終了時に `completed-with-errors` 状態を導入する
  (握りつぶしではなく、失敗一覧を run 結果に保持する)。
  - これは `IngestRun.status` の union (`"running" | "completed" | "failed"`,
    `src/ingest/ingest-contracts.ts`) を広げる**互換性のある破壊的変更**である。
    `GET /api/clone/ingest/runs/:id` の消費側 (`GeniusHttpClient`・Timer
    Delegation の polling・`spec/interface/api.md`) を同 PR で追随させる。
    「`completed` 以外は失敗」と判定している箇所が残ると、正常終了扱いの run が
    エラー扱いになる。
- **気付く形で出す**:
  - run が `failed` / `completed-with-errors` で終わったら Concordia chat へ
    通知を POST する。**endpoint はハードコードせず `genius.config.json`
    (`notify.concordiaBaseUrl`) 経由で解決する** (ポート/URL ベタ書き禁止 —
    CLAUDE.md)。実際の通知経路 (パス・payload 形状) は Lictor/Concordia 側の
    正本を実装時に確認する。`null` = 通知無効だが、無言にはせず起動時に
    「通知は無効」と 1 行出す。値が設定されていて到達不能な場合は fail-fast
    (通知の握りつぶし禁止。ただし ingest 本体の結果は通知失敗で覆さない)。
  - **通知 payload に載せてよいのは run id・ソース名・失敗件数・
    エラー種別/メッセージ要約・リポジトリ相対の文書パスだけ**。文書本文・
    カード本文・絶対パス (個人パスを含む) は載せない。Concordia の
    channel-archives は Genius 自身の Tier 1 ingest ソースであり、通知内容は
    次回 ingest で DB へ環流する。センシティブ素材がここを経由して public 側へ
    回らないよう、本文の転記は禁止する (`spec/data/schema.md` 「ログへ本文を
    出さない」「source_ref/path を公開 export へ含めない」と同じ扱い)。
  - Excubitor から拾えるよう、構造化エラーログを stderr/`logs/ingest.jsonl` に出す
    (既存 jsonl を継続)。同じ本文非転記ルールを適用する。
- **失敗文書の永続化 (カーソルとの整合)**: 現行のカーソルは
  `{mtimeMs, locator}` の単調な high-water mark (`src/readers/cursor.ts`) で、
  「run 全体を fail させる」現行挙動のおかげでカーソルが失敗地点より先へ
  進まず、再実行で必ず同じ文書に戻ってきていた。文書単位で続行するように
  変えると**カーソルが失敗文書を追い越す**ため、対策なしでは失敗文書が以後の
  増分 run で二度と読まれない — 「気付ける停止」を「気付けない取りこぼし」に
  すり替えることになる。したがって:
  - 失敗文書は run 結果 (メモリ) だけでなく**テーブルに永続化**する
    (`ingest_failures`: source, locator, mtime_ms, run_id, error_kind,
    error_message, resolved_at NULL)。本文は保存しない (§4 の非転記ルール)。
  - `--retry-failed` はこのテーブルを入力に、カーソルと無関係に該当 locator を
    再処理する。成功したら `resolved_at` を立てる。
  - `stats` / `GET /api/clone/ingest/runs/:id` に未解決の失敗件数を出し、
    「失敗を抱えたまま `completed-with-errors` が続いている」状態が見えるように
    する。
- **LLM フォールバック**: 通知を受けたセッションの LLM が対処を判断できるよう、
  再実行手順 (`ingest --sources <failed> --retry-failed`) と判断指針
  (リトライ / 該当文書 skip / 人間へエスカレーション) を README に明記する。
  自動リトライは実装しない (判断は LLM、実行はコマンド)。
- **診断可能なエラー記録 (2026-08-02, Memoria #694)**: 非転記ルールは
  「未知例外のメッセージを転記しない」であって「情報を捨てる」ではない。
  - 自前コードが組み立てる管理されたメッセージ (`SourceReaderError` /
    `EmbeddingError` / `DistillationBackendError` / `DistillationOutputError`)
    はそのまま (300 文字で切り詰めて) 記録してよい。ただし管理されたメッセージも
    設定由来の絶対パスを含み得る (`cannot open source directory: <root>`) ので、
    記録前に絶対パスは basename (`…/<name>`) へ落とす。
  - 未知例外は「クラス名 + `code` + cause 連鎖のクラス名 + スタック先頭
    フレーム (basename:行:列 のみ、絶対パス禁止)」に落とす。
    `error_message` が "Error" だけになる記録は禁止 (2026-07-31 に 484 件が
    診断不能になった実障害)。
  - LLM 出力の JSON 抽出はフェンス前後の解説文を許容する
    (`src/distill/json-completion.ts`)。抽出失敗の要約は SyntaxError の
    position と Zod issue の code/path のみで、出力断片は含まない。
- **ソース単位の隔離 (2026-08-02, Memoria #696)**: `listDocuments` など
  ソースレベルの失敗は当該ソースだけを `source-failed` として通知・ログし、
  残りのソースを続行して run を `completed-with-errors` で終える。
  `ingest_failures` には記録しない (文書 locator が無く `--retry-failed` が
  descriptor を復元できないため)。review ソースは日次差分レビュー
  (format_version 2, review.json のみ) の日付ディレクトリを「新しいフル形式
  レビュー無し」として読み飛ばす。`latest.json` が指す日付ディレクトリが
  存在しない (整理済み) 場合も同じく読み飛ばす — 1 プロジェクトの状態で
  review ソース全体を毎 run 落とさない。
  - 通知の再処理案内は失敗の scope で分ける。`--retry-failed` は
    `ingest_failures` を入力にするので文書単位の失敗にだけ付け、ソース単位の
    失敗には通常の再実行 (`ingest --sources <failed>`) を案内する。
    ソース単位の失敗に `--retry-failed` を付けると空振りするコマンドを
    LLM へ渡すことになる。

## 5. カード棚卸し WebUI (#7)

Traceability ID: `SPEC-GENIUS-HTTP-ORIGIN-BOUNDARY` {#SPEC-GENIUS-HTTP-ORIGIN-BOUNDARY}

- Hono に `/ui/` を追加し、静的 SPA (ビルドレスの素の HTML+JS または Vite 静的出力)
  を配信する。Genius 自身は認証を持たない。
- 待ち受け先は設定で決める (`server.bindHost`、既定 `127.0.0.1`)。既定のままなら
  この機で完結し、外からは届かない。`0.0.0.0` を書いた場合はすべての interface へ
  公開されるので、**Genius の前段でアクセス制御が済んでいること**が前提になる
  (Cloudflare Tunnel 等)。Genius の listener へ前段を迂回して直接到達できる経路は
  host firewall または container network で遮断する。公開側で待ち受ける場合、
  `src/server.ts` は起動時に 1 行明示する (無言で公開しない)。
- ただし「認証なしの更新系 UI をブラウザに置く」ため、ブラウザ経由の
  クロスオリジン攻撃面が新たに立つ (ユーザが開いている任意のページから
  更新 API を叩ける)。最低限の対策を実装に含める:
  - CORS を追加しない (`Access-Control-Allow-Origin` を返さない)。
  - 更新系 (POST/PATCH) は `Content-Type: application/json` を必須にし、
    単純フォーム送信を弾く。
  - `Origin` ヘッダがある場合は loopback origin、および
    `server.allowedOrigins` に明示された origin のみ許可する
    (`loopback-url.ts` の判定 + 完全一致リスト)。
    これは browser-origin guard であり、`Origin` のないクライアントを認証しない。
  - `allowedOrigins` は**完全一致の列挙**であり、ワイルドカードやサブドメイン
    一致を実装しない。scheme・host・port が 1 つでも違えば別 origin として拒否する。
    設定値は origin の形 (path・クエリ・資格情報を含まない) でなければ起動時に
    fail-fast させる。
- 機能:
  - 一覧: 象限・カテゴリー・タグ・全文 (`q`) フィルタ、作成日/confidence ソート、
    supersede 済み / retire 済みの表示切替 (独立した 2 トグル)
  - **SPEC-UI-LAZY-LIST: 初回表示ではカードを取得しない** (neco 指示 2026-08-09)。ヘッダの件数
    は「Load statistics」で明示取得する (2026-09-11 軽量化)。初回はカテゴリーだけを読み、
    質問一覧も「Refresh」で取得する。読み取り通信は15秒でエラーを表示し再操作できる。
    一覧は「Apply を押すと読む」旨の
    案内を出す。カードの取得は Apply 以降のみ。書き込みや選択の後の再読込も、
    一度でも Apply された後だけ行う (無言で一覧を読み始めない)。
  - 詳細: カード本文・sourceRef・supersede チェーンの表示
  - 編集: situation/judgment/rationale/tags/category の修正 (PATCH 経由)
  - 象限変更: visibility/domain の変更 (昇格時は二重チェック再実行 — §2)
  - supersede: 旧カードを選んで新カードで置き換える
  - retire: 置換先なしで単純に非活性化する / 復活させる (supersede とは独立)
  - 手動カード追加 (sourceRef 重複チェック付き — 既存の重複排除仕様に従う)
- 新規 API は既存 REST の拡張のみで賄う (一覧ソート追加・supersede チェーン取得・
  categories CRUD)。DELETE は引き続き作らない。

### 置換先なし retire の実装 (T8 + neco 追加指示 2026-07-30)

T8 時点では「単純に非活性化」を supersede の 3 操作 (既存カード ID で置換 /
新規カードを作って置換 / 置換リンク解除) に留め、置換先なしの retire は
スキーマ変更を伴う別タスクとしていた。neco の追加指示により**スキーマから
実装済み**。決定と形は以下。

- **状態は列 `clone_cards.retired_at INTEGER NULL`** (migration 004。NULL = 活性)。
  boolean フラグにしない理由: `superseded_by` と同じ「無ければ活性」形なので活性
  条件が `IS NULL` 2 本で済み既存行の backfill が不要、かつ
  `clone_card_revisions` は列名しか持たない (§2) ため boolean だと
  「いつ retire したか」がどこにも残らない。索引は retire 済みのみを対象にした
  部分索引 (活性側は全行に一致し索引の利得がない)。
- **活性条件の一元化**: 除外条件が 2 条件になり波及先が
  `card-repository` (list / count) / `vector-store` / `query-vector-port` /
  `distillation-card-gateway` / `stats-repository` (集計 + 公開 export) と広い。
  条件のコピーを増やさないよう `src/cards/active-card-sql.ts` に
  `notSupersededCondition` / `notRetiredCondition` / `activeCardConditions` /
  `activeCardClause` を置き、全箇所がそこを参照する (テーブル別名は引数で吸収)。
  1 箇所漏れると retire 済みカードが検索や**公開 export** に戻るため、
  条件のベタ書きを禁止する。
- **API**: `PATCH /api/clone/cards/:id` に `retired: true|false` (意図) を追加。
  時刻はサーバの clock が打つ (クライアントに `retiredAt` を渡させない —
  backdate や不整合な状態を作れないようにする)。retire 済みへの再 retire は
  no-op で最初の時刻を保つ。DELETE は引き続き作らない。変更は
  `clone_card_revisions` に列名 `retired_at` として記録する。
- **公開 export**: retire 済みは含めない。export DTO は supersede 済みと同様に
  retire 済みを返さないため `retiredAt` 列も持たない。
- **一覧**: `includeRetired` (既定 `false`) を `includeSuperseded` と同じ流儀で
  追加。2 つは独立に効く (retire と supersede は共存可能で、片方を外しても
  もう片方で非活性のままになり得る)。
- **UI**: Supersede パネル (置換あり) と Retire パネル (置換なし) を分離し、
  文言も「Replace with …」「Retire (no replacement) / Un-retire」と書き分ける。
  retire 済みカードは一覧・詳細で `retired` バッジ + 行の減光で示す。

## 6. Tier 2 全量投入 (#5)

- `ingest --tier2` の `--budget-files` 必須制約を撤廃し、未指定 = 無制限とする。
  明示指定した場合のみ上限として機能する (後方互換)。
- 撤廃対象は 4 箇所あり、**すべて同時に直す**。1 箇所でも残すと「無制限のつもりで
  上限がかかる」無言フォールバックになる:
  - `src/cli.ts` — `--tier2 requires --budget-files N` の throw
  - `src/api/routes/ingest.ts` — `budgetFiles is required when tier2 is true`
    (逆側の `budgetFiles requires tier2=true` は妥当なので残す)
  - `src/ingest/ingest-service.ts` — `Tier 2 ingest requires an explicit
    budgetFiles value` の throw、および**直後の `options.budgetFiles ?? 500`**。
    この既定値を残したまま throw だけ外すと、未指定が無制限ではなく暗黙 500 件に
    なる。未指定は `undefined` のまま下流へ渡す。
  - `src/readers/batch.ts` — `requireBudget` の `Tier 2 requires budgetFiles`。
    `undefined` を「上限なし」として扱えるようにする (全件処理)。
- 併せて `--budget-files 500` をベタ書きしている運用面も更新する:
  `package.json` の `ingest:tier2-nightly` スクリプトと、README の Tier 2 節
  (`node dist/cli.js ingest ... --tier2 --budget-files 500` の記述)、および
  `src/ingest/concordia-run-notifier.ts` の `retryHint` が通知に載せる再処理
  コマンド (run 単位の Tier 2 失敗で `--tier2 --budget-files 500` を案内していた。
  残すと「再処理のつもりで 500 件だけ読む」無言フォールバックになる)。
  `spec/interface/api.md` / `spec/feature/clone-db.md` §4 の
  「`--tier2 --budget-files N` 明示時のみ処理」も追随させる。
- Concordia Timer Delegation の夜間 job を budget なしに更新する。
  初回全量は時間がかかるため、初回のみ手動実行で消化してから timer に乗せる。
  上限が外れることで 1 run の実行時間が伸びる点に注意し、timer 側の完了待ち
  タイムアウトを初回実測に合わせて設定する。

## 7. 運用タスク (コード外)

- Timer Delegation の実登録: 日次 Tier 1 (`ingest`) + 夜間 Tier 2 (全量)。
  完了条件は run polling で `completed` / `completed-with-errors`。
- Excubitor catalog (`excubitor.catalog.yaml`) の見直し。**要 neco 承認** —
  共有インフラ lifecycle は自己判断しない。
  - 変更内容: `autostart: false` → `true`、`restart_policy: on-failure` を明示
    (従来はキー自体が未設定 = Excubitor 既定に委ねており、落ちたら止まったまま)。
  - 根拠: 日次 ingest は CLI から loopback の `POST /api/clone/ingest/run` を
    叩くため、サービスが落ちていると取り込みが起動しない。
  - 未確認事項 (承認時に Excubitor 側の正本で確認する):
    - `restart_policy` の値語彙。`on-failure` が `ServiceSchema` の enum に
      含まれるか。Genius 側 CI は catalog fragment を検証しないため、不正値・
      未知キーは Excubitor の読み込み時まで発覚しない (fragment ごと reject
      されると Genius が catalog から消え、意図と逆になる)。
    - 再起動のバックオフ有無。`npm run start` は `node dist/server.js` なので、
      `dist/` 未ビルドや `genius.config.json` 欠損の host では起動即失敗し、
      バックオフが無いと再起動ループになる。
  - この変更は run 単位の失敗を検知しない (プロセスは生きたまま失敗し得る)。
    そちらは §4 の通知 + `completed-with-errors` が担当で、代替にはならない。
- 未マージ PR のマージ判断: frontmatter fix (ingest 失敗の一因の可能性)。
  蒸留プロンプト calibration docs は 4dfc4cd で main に入っているため対象外。
  PR 番号は GitHub 側で要確認 (本 spec 執筆時の番号は当てにしない)。
- 本体フォルダの checkout を main に戻す (現在 `fix/frontmatter-nested-metadata`)。

## 8. タスク分割 (フルセット実装)

| task | 内容 | 依存 |
|---|---|---|
| T1 | migration: `category` 列 + `card_categories` + `clone_card_revisions` + seed + `spec/data/schema.md` 追記 | — |
| T2 | distiller: category 出力追加 + 統制語彙 validation + プロンプト語彙の table 由来化 | T1 |
| T3 | backfill: `categorize --missing` バッチ (安価モデル分類) | T1 |
| T4 | 検索系: query/query-batch/cards/export/MCP/hook の categories 対応 + categories CRUD API + `spec/interface/api.md` 追随 | T1 |
| T5 | ingest 隔離: 文書単位エラー継続 + `ingest_failures` 永続化 + `completed-with-errors` + `--retry-failed` + status union の消費側追随 (client/api.md) | — |
| T6 | 通知: run 失敗の Concordia chat 通知 (`notify.concordiaBaseUrl` 設定追加・payload の本文非転記) + README の LLM 判断指針 | T5 |
| T7 | Tier 2 budget 無制限化 (§6 の 4 箇所 + 既定 500 撤去) + npm script/README/spec 追随 | — |
| T8 | 棚卸し WebUI (`/ui/`) + supersede チェーン API + revisions 記録 + **PATCH 昇格時の二重チェック再実行 (§2 — 新規実装)** | T1, T4 |
| T9 | 運用: Timer 実登録・初回 Tier 2 全量・autostart 見直し (要承認) | T5–T7 |

T1–T8 は 1 PR に集約せず、T1+T2+T3 (schema/蒸留)、T4 (検索)、T5+T6 (ingest)、
T7、T8 (UI) の 5 PR 程度を想定。実装は Codex 委託可 (fmt 必須・grep 非依存の
テストを含める — 委託規約に従う)。

---

## 9. 死活と準備状態の分離 (2026-08-12)

Traceability ID: `SPEC-GENIUS-HEALTH-READINESS` {#SPEC-GENIUS-HEALTH-READINESS}

`/healthz` は **フロントワーカー (HTTP プロセス) が応答できるか**だけを答える。
カードも Ollama も見ない。依存込みの判定は `/readyz` に分ける。

**根拠 (実測)**: 依存確認込みの `/healthz` は 0.79〜1.02 秒かかる。Excubitor の probe 予算は
1 秒 (`src/scanner/health.ts` の既定・catalog から変更不可) なので、健全でも 3 回に 1 回
timeout し、監視画面では停止扱いになっていた (2026-08-12 時点で 24 時間 19 incidents、
uptime_ratio 0.11)。**依存の遅さを生存判定に混ぜると、生きているサービスを落ちていると
報告する**。切り分ければ `/healthz` は I/O 無しの同期応答になり、probe 予算に対して
桁で余裕が出る。

| endpoint | 見るもの | 応答 |
|---|---|---|
| `GET /healthz` | プロセスが応答できるか (I/O 無し) | 常に `200 {"ok":true}` |
| `GET /api/health` | 同上 (I/O 無し)。LUDIARS 共通の形で、C++ 版だけが持つ | 常に `200 {"ok":true,"service":"genius","version":…}`。版は `EXCUBITOR_SERVICE_VERSION` → `GENIUS_SERVICE_VERSION` → `unknown` |
| `GET /readyz` | 埋め込みバックエンド疎通 + カード件数 | `200` / 依存不可なら `503` |

- Excubitor catalog の health は `/healthz` のまま (速くなるだけで移行不要)。
- 依存まで見たい運用ジョブ (毎朝の ingest 等) は `/readyz` を使う。
- **起動時にカードを読まない**という不変条件もここに含む。`createRuntime` は
  migration と埋め込みモデル登録しか触らず、カード表への最初のアクセスは
  実リクエストが来てからにする。

## 10. 頻出カードグループのキャッシュ (2026-08-12)

Traceability ID: `SPEC-GENIUS-CARD-GROUP-CACHE` {#SPEC-GENIUS-CARD-GROUP-CACHE}

「カードグループ」= ある絞り込み条件が選ぶカードの並び (一覧 1 ページ分)。
同じ条件が繰り返し引かれる形 (WebUI の再表示、ページ送りの往復、決まったカテゴリを
見に来る運用ジョブ) だけを覚える。

- **一度目は覚えない**。`cardGroupCache.hotThreshold` 回 (既定 2) 引かれて初めて保存する。
  1 回きりの探索的な絞り込みまで保存すると、当たらないままメモリを食う。
- **無効化はカード表の書き込み版で行う**。同一 `CardRepository` の書き込み回数と
  SQLite `PRAGMA data_version` を組み合わせ、キャッシュは現在の版を持つ。版がずれれば
  全 entry を破棄する。同一 runtime の ingest / API / feedback に加え、別プロセスの
  `categorize --missing` が別接続から commit した場合も検知する。
- 上限は `cardGroupCache.maxEntries` (既定 64)。超過分は最後に使われたものから捨てる。
- 頻度判定の参照回数も同じ上限の LRU とし、一度きりの `q` を無制限に保持しない。
- 返す配列は複製する (呼び出し側の並べ替えで保存物を壊さない)。

キャッシュしないもの: ベクトル検索の結果 (クエリ文ごとに違うため当たらない。埋め込み自体は
`embedding_cache` が既に持っている)、カード 1 枚の取得 (DB の主キー引きで十分速い)。

## 11. running 中の進捗可視化 (2026-08-26)

Traceability ID: `SPEC-GENIUS-INGEST-RUN-PROGRESS` {#SPEC-GENIUS-INGEST-RUN-PROGRESS}

現状の問題: `IngestRunStore.create()` は `distill_runs.files_processed` を 0 で
INSERT し、`finish()`/`fail()` (run 完了時) までこの値を更新しない。したがって
`GET /api/clone/ingest/runs/:id` は run が `running` の間ずっと `filesProcessed: 0`
を返し続ける。実際は `logs/ingest.jsonl` の `document-completed` イベントで
文書ごとの進捗が着実に記録されているにもかかわらず、外形監視 (日次 ingest
delegation の polling) からは「進捗ゼロで停滞している」ように見え、実際には
正常に進行中の run を誤って停滞と判断させる。

- **文書単位で `distill_runs` へ反映する**: `IngestRunStore` に
  `progress(id, totals): void` を追加し、`IngestService#processDocument` が
  1 文書の蒸留に成功するたびに現在の累積 `totals` を書き込む
  (`src/ingest/ingest-service.ts`, `src/ingest/sqlite-ingest-stores.ts`)。
  `status`/`finished_at`/`notes` は更新しない — run の完了判定は従来どおり
  `finish()`/`fail()` の責務のまま。
  - source 丸ごとスキップ (`allowMissing` によるスキップ) や source レベル
    失敗はこの対象にしない。個々の文書処理ではないため。
- **これにより解決するもの**: `GET /api/clone/ingest/runs/:id` を polling する
  運用ジョブ (日次 ingest delegation 等) が、run 開始直後の
  `filesProcessed: 0` を早期に「停滞」と誤判定するリスクを下げる。ログ
  (`ingest.jsonl`) を tail する必要なく API だけで進捗を確認できる。

### 11.1 落ちたプロセスが残した run (2026-12-25)

Traceability ID: `SPEC-GENIUS-INGEST-RUN-INTERRUPTED` {#SPEC-GENIUS-INGEST-RUN-INTERRUPTED}

取り込みの途中でプロセスが落ちると、run の行は `running` のまま残る。待つ側 (CLI の
`ingest`、日次の取り込み) は、終わらない run を待ち続ける。

- C++ 版の `genius serve` は、待ち受けのポートを取った直後に、`finished_at` の無い run を
  `failed`、`error` は `Ingest failed: interrupted` で閉じる。
- ポートを取る前には閉じない。先に動いている genius の run を落とさないため。
- そこまでの件数 (`filesProcessed` など) は残す。`failedDocuments` は、その run が
  `ingest_failures` に残した件数にする。
- §4 と同じく、`logs/ingest.jsonl` に `run-failed` を書き、Concordia へ知らせる。
- 取り込みは自動ではやり直さない。cursor はソースを読み終えてから進むので、次の普通の run がそのソースを読み直す。

## 12. dist 鮮度チェック (2026-08-29)

Traceability ID: `SPEC-GENIUS-BUILD-FRESHNESS` {#SPEC-GENIUS-BUILD-FRESHNESS}

現状の問題: 上記 §11 の fix (commit 3313e33/4152037, 2026-08-26 main マージ) を
反映した後も、2026-08-29 の日次 ingest run (`01M17EW8CHDEZA7C2FEYAZ21NP`) で
「`filesProcessed: 0` のまま停滞している」ように見える表示バグが**再発**した。
原因は fix 自体の不備ではなく、Excubitor 常駐プロセス (`node dist/server.js`)
が `npm run build` を再実行されないまま起動し続けていたこと — `dist/ingest/*.js`
が fix マージ前 (2026-08-25 15:31 ビルド) のまま古く、`progress()` 呼び出しを
持たない旧ロジックで動いていた。`logs/ingest.jsonl` 上は `document-completed` /
`cardsCreated` が着実に進んでいたため、run は実際には正常進行していた。

`restart_policy: on-failure` の Excubitor 管理下では、`src/` の変更や main への
マージだけではプロセスは再起動されない (クラッシュ時のみ再起動) ため、
「コードは直った」と「動いているプロセスに反映された」の間にビルド漏れという
無音のギャップが生まれる。これはコードからは検知できず、運用ジョブが毎回
DB を直接 SELECT して `dist/` のファイル時刻と突き合わせない限り気づけない。

- **起動時に一度だけ `dist/` の鮮度を評価する**: `src/runtime/build-freshness.ts`
  の `checkBuildFreshness()` が `src/**/*.ts` (declaration ファイル除く) と
  対応する `dist/**/*.js` の有無と mtime を比較し、出力が無いか src が新しい
  ファイルが 1 件でもあれば `stale: true` を返す。`dist/` 自体が存在しない
  (未ビルド) 場合は
  stale 扱いにしない — それは起動失敗として別途顕在化するため。
- **起動を止めない**: ビルド鮮度は「設定不備」ではなく運用上の警告なので、
  fail-fast (起動中断) はしない。`src/server.ts` が起動直後に stderr へ
  `[build] dist/ appears stale ...` を出し、`createRuntime({ buildStale })`
  経由で `HealthService` に伝搬、`GET /readyz` の応答に `buildStale: boolean`
  として乗る。`/healthz` (§9 の理由により I/O 無し・依存を見ない契約) には
  含めない。鮮度確認自体が I/O エラーになった場合も、診断を stderr に出して
  起動は継続し、`buildStale: false` とする。
- **検知後の対処は引き続き人間 / Excubitor の担当**: このチェックは「古い
  ビルドで動いている」ことを可視化するだけで、`npm run build` の実行や
  サービス再起動を自動では行わない (既存方針: サービス起動・再起動は
  Excubitor / 人間の担当)。運用ジョブは `buildStale: true` を見たら
  ingest 停滞ではなくビルド更新の必要性として報告する。

## 13. reader I/O のタイムアウト (2026-09-01)

Traceability ID: `SPEC-GENIUS-INGEST-READER-IO-TIMEOUT` {#SPEC-GENIUS-INGEST-READER-IO-TIMEOUT}

現状の問題: 2026-09-01 の Tier1 run (`01M1CKP6D2EG2TPD2S0EPG0SNA`) は
`filesProcessed=0` のまま 6 分超無進行、`logs/ingest.jsonl` と stderr の
両方にこの run 分のログが 0 件だった (`run-started` すら次のイベントが
続かない)。§11/§12 の既存 fix はどちらも適用済みで無関係と確認済み。
後に `/healthz` (§9 の契約により I/O 無し・応答時間はイベントループの
空き具合そのもの) までタイムアウトし始めた。この後者は未解決 Promise
だけでは説明できず、同じ原因だったかは特定できていない。

調査で判明した欠落: run 開始後の I/O 経路はほとんどが既にタイムアウト付きだった
(Claude CLI 完了 5 分、Claude CLI readiness 10〜30 秒、jsonl ロガー
append 5 秒 — `2026-08-04-ingest-jsonl-logger-hang.md` で対策済み、
Memoria reader の fetch 30 秒)。しかし `IngestService#ingestSource` の
`reader.listDocuments()` と `#processDocument` の `reader.readDocument()`
だけは無時限の await のままだった。ここが返らなければ、呼び出し前に書く
`run-started` / `source-started` より後の進行が止まる。ただし今回の観測は
当該 run のログ自体が 0 件だったため、この欠落だけでは症状全体を説明できず、
実際の詰まり箇所と `/healthz` timeout の原因は事後特定できていない。
また、イベントループ自体が塞がれた場合は timer callback も実行されないため、
本節の timeout はそのケースを解消しない。

- **`listDocuments`/`readDocument` の両方に上限を掛ける**:
  `src/ingest/ingest-service.ts` の `withReaderTimeout()` が reader 呼び出しを
  ラップする。`listDocuments` は 120 秒、`readDocument` は 60 秒。
- **タイムアウトは既存の分類・隔離経路にそのまま乗せる**: `SourceReaderError`
  を投げるので、`listDocuments` の timeout はソース単位の失敗
  (Memoria #696 と同じ経路、`errorKind: source-read-failed`)、`readDocument`
  の timeout は文書単位の失敗 (`ingest_failures` に記録され
  `--retry-failed` の対象になる) として run を止めずに続行する。
- **元の Promise 自体は打ち切れない**: 呼び出し側が既に受け取った汎用 Promise
  には共通の cancel API が無いため、タイムアウト後も元の呼び出しは宙に残る。
  reader 自身が `AbortSignal` 等を扱う場合のキャンセルは reader の責務とする。
  jsonl ロガーの既存対策と同じトレードオフを踏襲し、以後の run 進行は
  それを待たずに進める。
- **reader stall の診断材料**: `errorKind: source-read-failed`
  かつメッセージに `listDocuments timed out` / `readDocument timed out` が
  含まれるログが出れば、event loop が応答可能である限り、どの `source` の
  どちらの呼び出しで詰まったかがログだけで分かる。

## 14. 終了したセッション由来の未回答判断の discard (2026-11-24)

Traceability ID: `SPEC-GENIUS-ENDED-SESSION-DISCARD` {#SPEC-GENIUS-ENDED-SESSION-DISCARD}

neco 指示 (2026-11-24): 「すでに終了したセッション (現状管制が持つアクティブでない
セッション) の判断カードは捨ててよい」「Genius の ingest でも問題になってた。そっちの
ケースでも捨てる。状態に discard を用意して学習にも使わないようにする。」
(Concordia 側の管制カードには別の担当が同じ規則を入れる。本節は Genius 側。)

### 14.1 調査結果 — 答えの無い判断はどこから入るか

- **Tier 2 transcript (`claude-jsonl`)**: `DistillationService.distill` は transcript
  全文を蒸留 LLM へ渡す。Lictor で包んだセッションでは、AI が人間へ選択を求めるとき
  `ask` マーカー (```` ```ask ```` フェンス) を出してターンを終え、人間の返信を待つ。
  セッションがそのまま終わると、末尾に「AI の提案と選択肢だけがあり、人間の答えが
  無い」部分が残る。蒸留はこれを他の部分と区別しないため、AI の未確認の提案が
  `judgment` として活性カードになりうる。これが学習経路への混入点。
- **元のセッションの特定**: Claude の JSONL ファイル名は Claude 側の session uuid で、
  Concordia の session id (`lictor-<uuid>`) とは別物。本文中の `lictor-...` は親
  セッションの id などが混ざるので使えない。構造的な手掛かりは
  `attachment.type = "environment"` 記録の `snapshot.additionalWorkingDirectories`
  に Lictor が足す `.../lictor/sessions/lictor-<uuid>` だけ (起動直後、数行目に出る)。
  `src/readers/claude-session-origin.ts` がこれを最初の 500 行から読む。
  0 件・複数 id は「特定できない」。
- **`codex-jsonl`**: Concordia session id の構造的な手掛かりが無い。特定できない扱い
  (= discard しない)。
- **`session-logs` / `channel-archives` / `memory` / `review` / `memoria`**:
  session-logs は session-end 時に書く要約で、未決事項は「残っていること」として
  散文で残り、`ask` のような未回答の構造を持たない。他も会話 turn 構造を持たない。
  本節の対象外 (判定の手掛かりが無いものを推測で捨てない)。
- **補完質問**: 質問は活性カードの穴 (低確信度・矛盾・curation・カテゴリー偏り) と
  query_log から作る (active-questioning.md §1)。Tier 2 transcript 由来のカードに
  付いた質問は、元のセッションが終わっていて回答の当てが無いまま `open` で残り、
  `questions.maxOpen` (20) を埋める。2026-09-03 の「動いてない」と同じ滞留
  (open 20/20 で `QuestionGenerationService` が新規生成ごと止まる) がここからも起きる。
- **セッションが終わったか**: Concordia の `GET /v1/sessions/:id` (loopback)。
  `session.status` が `ended` / `lost` / `abandoned` (purge 済みで transcript だけ残る
  合成セッション) を終端とする。`active` / `blocked` は継続中。接続先は既存の
  `notify.concordiaBaseUrl` (run 通知・質問 relay と同じ設定)。

### 14.2 状態と遷移

- **カード**: `clone_cards.discarded_at` (epoch ms) / `discard_reason`
  (`ended-session`、統制語彙は `src/domain/discard.ts`)。2 列は揃って NULL か揃って
  非 NULL (migration 013 の CHECK)。
  - 遷移は**作成時の 1 回だけ**: `未作成 → discarded`。活性カードを後から discard
    する経路は作らない (既存行の一括 discard は運用判断で、コードの自動処理ではない)。
  - `discarded → 活性` の遷移は無い。後から人間の答えが届いても自動では戻さない。
    `CardRepository.save` (PATCH) は discard 列を UPDATE しない。
  - retire (人が落とした) / supersede (置き換えた) とは独立。
- **質問**: `questions.status` に `discarded` を足す (`open → discarded`)。
  `discarded_at` / `discard_reason` を持ち、`status = 'discarded'` と
  `discarded_at IS NOT NULL` は CHECK で一致させる。`dismissed` は人間の却下として
  そのまま残す (意味が違う: dismissed = 人が要らないと判断、discarded = システムが
  答えの見込み無しと判断)。`discarded` は終端で、`answered` へは遷移しない。

### 14.3 不変条件

1. **活性の定義は 1 か所**: `src/cards/active-card-sql.ts` に
   `discarded_at IS NULL` を足した。一覧・件数・ベクトル検索・照会 port・蒸留の
   重複判定・公開 export・質問の穴検出 (低確信度・矛盾・カテゴリー偏り)・席・
   「結果は?」の後日配信はすべてここから読むので、discarded は出ない。
2. **活性を通らない経路も閉じる**: curation の穴検出 (retire 済みを対象にする) と
   outcome 統計 (`card_outcomes` を数える) は discarded を明示的に除く。Elegantia の
   送出適格 (`qualityRouteEligible`、契約 C-10) は discarded を不適格にする。
   評価 (`feedback`)・成果 (`outcome`)・席の決定 (`seats`) の書き込みは discarded
   カードを `CardDiscardedError` (HTTP 409) で拒否する。評価 (`src/eval`) は
   QueryService → 照会 port を通るので活性だけを見る。
3. **unknown を終了扱いにしない**: Concordia に届かない・404・想定外の status・
   session id を特定できない — どれも discard しない (ログに理由を 1 行出す)。
4. **人間の答えがあるものは捨てない**: 質問は回答行が 1 件でもあれば (card 未作成の
   保存済み回答を含む) discard しない。transcript は末尾 (最後の user turn より後)
   の `ask` だけを未回答とし、その後に user 記録があれば答えがあったとみなす
   (hook 由来の user 記録も数えるので、迷う場合は捨てない側に倒れる)。
5. **discarded は学習・判断に効かない**: discarded の質問は `maxOpen` に数えない・
   配信しない・返信を取り込まない。後から届いた回答は UI では
   `QuestionDiscardedError` (409)、Discord では無視し、どちらも理由を warn に出す
   (黙って捨てると回答者が反映されたと誤解する)。

### 14.4 ingest の振る舞い

`EndedSessionDistiller` (`src/ingest/ended-session-distiller.ts`) が蒸留器を包む。
次の 3 条件が全部揃ったときだけ振る舞いを変え、1 つでも欠ければ従来どおり全文を
通常の蒸留へ渡す:

1. reader が Concordia session id を特定できた (`metadata.concordiaSessionId`)。
2. 末尾に答えの無い `ask` がある (`src/ingest/unanswered-tail.ts`)。
3. Concordia が終端状態と答えた。

揃ったときは、最後の user turn までを通常どおり蒸留し、末尾の turn だけを
`DistillationService.distillDiscarded` で蒸留して `discard_reason = 'ended-session'`
で保存する。`distillDiscarded` は重複判定・統合をしない (統合は既存の活性カードを
supersede するので、答えの無い判断が人間の判断を押し出す) し、Elegantia の
受け口にも渡さない。同じ sourceRef のカードが既にあれば触らない — 以前の run で
(セッション継続中に) 活性として入ったカードは活性のまま残る。

Tier 2 transcript は materialize しない契約 (§6) なので、末尾判定と分割は
transcript を turn 単位で読み直す (reader の content は反復のたびにファイルを
開き直す)。1 文書あたり読み取りは判定 1 回 + 蒸留 2 回 (前半・末尾) になる。

### 14.5 補完質問の sweep

`EndedSessionQuestionSweeper` (`src/questions/ended-session-question-sweeper.ts`) を
ingest 完了後の後処理 (`IngestQuestionHook`) で**質問生成の前に**回し、空いた枠を
同じ run の生成に使う。sweep の失敗は warn に出して生成を止めない。

- 質問の元セッション = 根拠カード (`card` / `card-context` / `card-pair` の両側) の
  sourceRef (`claude-jsonl:<locator>#...`) が指す transcript の Concordia session。
  カードを持たない質問 (`query_log` / `category` だけ) は対象外。
- 根拠カード**すべて**で元のセッションが特定でき、Concordia が終端と答えたときだけ
  `discarded` にする。1 回の sweep の中では同じセッションを 1 回だけ問い合わせる。
- transcript が消えた等で引けない質問は残し、理由を warn に出す。

### 14.6 無効化

`notify.concordiaBaseUrl` が null なら ingest のデコレータも質問の sweep も配線せず、
起動時に `[sessions] ended-session discard is disabled` を 1 行出す (無言で片方の
挙動だけ変えない)。

### 14.7 範囲外 (親セッションの判断待ち)

- 本番 DB の既存行 (過去に活性として入った終了セッション由来カード・open 質問) の
  一括 discard。質問については、通常の ingest 後処理の sweep が最初の run で
  対象を discard する点に注意 (コードの自動処理として本節の範囲に含む)。
- Genius の再起動・反映。
