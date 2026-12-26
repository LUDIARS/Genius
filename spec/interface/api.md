# Genius API / 設定

ここには、今の HTTP の要求と応答の細かい形、CLI、MCP、hook、設定を置く。すべての API の一覧と、作り直した後の定義
(答え方、期限、チェーンの木、エラーの `code`) は [README.md](./README.md) にある。

## HTTP API (port 4230, Hono)

| Method | Path | 説明 |
|---|---|---|
| GET | `/healthz` | `{ok:true}` — フロントワーカーの生存のみ。依存を見ない (operations.md §9) |
| GET | `/api/health` | `{ok:true, service:"genius", version}` — LUDIARS 共通の形の生存確認 (C++ 版だけ。依存を見ない) |
| GET | `/readyz` | `{ok, model, cards, ollama, buildStale}` — 依存込みの準備状態と起動時の `src/` / `dist/` 鮮度判定。依存不可なら 503 |
| POST | `/api/clone/query` | `{text, domain?, visibility?, categories?, k?=8}` → `{cards:[{...card, score}], tookMs}` (`categories` は統制語彙の OR フィルタ。統制外の値は 400) |
| POST | `/api/clone/query-batch` | `{queries: [{text, domain?, visibility?, categories?, k?=8}, ...]}` → `{results: [{cards, tookMs}, ...]}` (1〜N クエリを 1 回の embed 呼び出しに集約。p95 改善策、上限50件) |
| GET | `/api/clone/cards` | 一覧。`?domain=&visibility=&category=&tag=&q=&limit=&offset=&sort=&order=&includeSuperseded=&includeRetired=&includeDiscarded=` (q は LIKE。category は統制語彙、統制外は 400。`sort=createdAt\|confidence` 既定 `createdAt`、`order=asc\|desc` 既定 `desc`、`includeSuperseded` / `includeRetired` / `includeDiscarded` は `true\|false` 既定 `false` で**独立**に効く。discarded (operations.md §14) は `includeDiscarded=true` でだけ出る。統制外の sort/order/真偽値は 400) |
| GET | `/api/clone/cards/:id` | 単体 |
| GET | `/api/clone/cards/:id/supersede-chain` | supersede 履歴 → `{card, supersedes: [...], supersededBy: [...]}`。`supersedes` = このカードが (推移的に) 置き換えた旧カード群 (同一カードを指す旧カードが複数あり得るため配列)、`supersededBy` = `superseded_by` を前方に辿った置換カード列。未知 ID は 404 |
| POST | `/api/clone/cards` | 手動カード追加 (public は保存直前に共通センシティブ検査。`category?` は統制語彙、統制外は 400) |
| PATCH | `/api/clone/cards/:id` | 本文修正 / supersede / retire / 象限・category 訂正 (訂正時は再埋め込み)。`retired: true\|false` で置換先なしの非活性化と復活 (retire 時刻はサーバの clock が打つ。クライアントに時刻を渡させないため `retiredAt` は受け付けない。retire 済みへの `retired: true` は no-op で最初の時刻を保つ)。body に `changedBy?: "ui"\|"api"\|"cli"` (既定 `api`)。象限/category/retire 変更は `clone_card_revisions` に列名のみ記録。**昇格 (sensitive→public) は `LlmPublicCardGate` を再実行し、sensitive 判定なら 409 で拒否** (無言降格しない)。降格は無条件許可 |
| POST | `/api/clone/cards/:id/feedback` | `{rating, queryId?, source?, note?, publicOnly?: true}` → 201 + `{id, summary, archived}`。rating は4値のみ。`publicOnly: true` は sensitive カードを 403 で拒否し、`false` は 400 |
| GET | `/api/clone/cards/:id/feedback` | `{summary, recent, archivedByFeedback}`。recent は note/source を含むため公開 export には転用しない |
| PUT | `/api/clone/cards/:id/outcome` | `{adoptedDecision, actualResult, verdict: "match"\|"mismatch", recordedBy, via?: "api"\|"ui"\|"cli"}` → 200 + outcome (上書き、`recordedAt` はサーバ時計)。無いカードは 404 (spec/feature/judgment-outcome.md §2) |
| GET | `/api/clone/cards/:id/outcome` | `{outcome}`。未記入 (既存カード) は `null` |
| GET | `/api/clone/stats/outcome` | `?seat=&from=&to=` — 席別の一致率 `{total, match, mismatch, matchRate, bySeat}`。期間は判断日で切る (judgment-outcome.md §5) |
| GET | `/api/clone/outcome-proposals` | `?status=proposed\|confirmed\|rejected&limit=&offset=` (limit は 1-500) → `{proposals}`。行動ログから作った outcome の案 (C++ 版だけ。spec/feature/outcome-lifelog.md §6) |
| POST | `/api/clone/outcome-proposals/:cardId/decision` | `{action:"confirm"\|"reject", by, via}` / `{action:"correct", by, via, verdict, adoptedDecision, actualResult}` → `{proposal, outcome}`。決まった案への再操作は 409 (C++ 版だけ) |
| GET | `/api/clone/stats/outcome-proposals` | 案の状態ごとの件数 (C++ 版だけ) |
| GET | `/api/clone/seat-proposals` | `?status=proposed\|confirmed\|rejected&limit=&offset=` → `{proposals, coverage}` |
| POST | `/api/clone/seat-proposals/generate` | `{limit?: 1..50}` → `{scanned, proposed, failed}`。席も提案も無い active カードを 9 席 + none へ分類した提案を作る (確定はしない) |
| POST | `/api/clone/seat-proposals/:id/decision` | `{action:"confirm", decidedBy, seat?}` / `{action:"reject", decidedBy}`。確定済みへの再操作は 409 |
| GET | `/api/clone/categories` | カテゴリー統制語彙の一覧 → `{categories: [{name, description, createdAt}]}` |
| POST | `/api/clone/categories` | カテゴリー追加 `{name, description}` → 201。重複は 409。DELETE は提供しない |
| POST | `/api/clone/ingest/run` | `{sources?: string[], tier2?: boolean, budgetFiles?: number, allowMissing?: boolean, retryFailed?: boolean}` → run id (非同期実行)。`budgetFiles` は `tier2=true` の時のみ指定可・未指定は上限なし (全未読ファイル)、明示時のみ Tier 2 の読み取り上限。`retryFailed=true` は `ingest_failures` の未解決文書だけをカーソル無関係に再処理する (`budgetFiles` と併用不可)。C++ 版は、終わっていない run が同じソースを使っていれば 409 (Node 版は 400)。その run が終われば通る |
| GET | `/api/clone/ingest/runs/:id` | 実行状況 (distill_runs)。`status` は `running \| completed \| completed-with-errors \| failed` の 4 値 union — **「completed 以外は失敗」と判定しない** (`completed-with-errors` は正常終了扱い)。`failedDocuments` (この run で隔離された失敗文書数) と `unresolvedFailures` (run 対象ソースの未解決失敗件数) を含む。C++ 版は、落ちたプロセスが残した run を次の起動で `failed` にする (`error` は `Ingest failed: interrupted`) |
| GET | `/api/clone/stats` | 象限別カード数 / tier 別 / 最終 ingest / `superseded` / `retired` / `discarded` / `active` (= 活性カード数) / `total` / `unresolvedIngestFailures` (全ソースの未解決失敗件数) |
| GET | `/api/clone/export` | `?visibility=public[&category=]` — **活性**な public カードの JSON export (supersede 済みと retire 済みは含めない。datahub push 用素材で push 自体はスコープ外。category は統制語彙、統制外は 400。C++ 版は知らない項目も 400) |

- カード DTO (一覧・詳細) は `outcome` (未記入は null) と、人間が確定した `seat`
  (未確定は null) を含む。一覧はどちらも 1 本の一括取得で引く。
- カード DTO (一覧・詳細) は rating 別の `feedback` 集計を含む。一覧は1本の
  grouped query で集計し、note/source は含めない。
- カード DTO (一覧・詳細・query 結果) は `supersededBy` と `retiredAt`
  (epoch ms / `null`) を含む。公開 export DTO は retire 済み・supersede 済みを
  そもそも返さないため、`supersededBy` と同様に `retiredAt` も持たない。
- DELETE は提供しない (supersede / retire で代替。カテゴリーも削除不可)。
- Genius 自身は認証を持たない。待ち受け先は `server.bindHost` (既定 `127.0.0.1`)。
  loopback 以外へ bind する場合は前段のアクセス制御を必須とし、listener への直接到達は
  host firewall または container network で遮断する。Origin 判定は認証の代替ではない。

## 棚卸し WebUI (`/ui/`)

| Method | Path | 説明 |
|---|---|---|
| GET | `/ui` | `/ui/` へ 302 |
| GET | `/ui/*` | ビルドレス静的 SPA (`ui/` ディレクトリ) の配信 |

- 配信は拡張子ホワイトリスト (`html` / `css` / `js` / `mjs` / `svg` / `ico`) のみ。
  それ以外・`..` を含むパス・絶対パス・NUL・バックスラッシュは 404
  (パストラバーサル不可)。ディレクトリ指定は `index.html` に解決する。
- レスポンスは `Cache-Control: no-store` + `X-Content-Type-Options: nosniff` +
  `Content-Security-Policy: default-src 'self'; base-uri 'none'; form-action 'none'; object-src 'none'`。
- UI はカード操作について既存 REST のみを使う (専用エンドポイントを持たない)。
  PATCH には `changedBy: "ui"` を送る。質問キューだけは下記の専用 endpoint を使う。

### 補完質問 (`/api/clone/questions`)

Traceability ID: `SPEC-GENIUS-ACTIVE-QUESTION-HTTP` {#SPEC-GENIUS-ACTIVE-QUESTION-HTTP}

`spec/feature/active-questioning.md` §3.1・§4。loopback 限定なので sensitive な
質問もそのまま返す。**公開 export には一切出さない。**

| Method | Path | 説明 |
|---|---|---|
| GET | `/api/clone/questions` | 質問キュー一覧。`status` (`open`/`answered`/`dismissed`/`discarded`、既定は discarded 以外の全件 — discarded は明示指定でだけ読む)・`limit` (1-200, 既定 50)・`offset` |
| GET | `/api/clone/questions/:id` | 単一質問。未知 id は 404 |
| POST | `/api/clone/questions/:id/answer` | 回答して質問を `answered` にし、カードを 1 枚作る |
| POST | `/api/clone/questions/:id/dismiss` | 質問を `dismissed` にする (以後同じ対象を訊かない) |

- 一覧の各要素は `questions` テーブルの列に加えて、`targets` (根拠)・`answers`
  (保存済み回答、`cardId` 付き)・`pairCardIds` (矛盾質問の 2 枚、昇順) を持つ。
- 回答 body は `{ "text": string, "winnerCardId"?: string }`。`answeredVia` は
  受け付けない — この経路は loopback UI 専用なので常に `ui` で記録する
  (Discord 経路は自分で `discord` として記録する)。
- **矛盾質問 (`gapKind: "contradiction"`) は `winnerCardId` 必須**。ペアに含まれない
  id や未指定は **409**。負けた側は回答から作られたカードで supersede される。
- 棚卸し由来 (`gapKind: "curation"`) で対象カードが retire 済みなら、回答から
  作られたカードを置き換え先として対象を supersede する。
- 既に `answered` / `dismissed` / `discarded` の質問への回答・却下は **409** (二重操作を無言で
  握りつぶさない)。`discarded` (元セッション終了で答えの見込み無し、operations.md §14)
  への後からの回答は取り込まず、理由を warn ログに残す。
- discarded のカードへの評価 (`POST /api/clone/cards/:id/feedback`)・成果の記録・
  席の決定は **409** (`CardDiscardedError`)。参照 (GET) は通常どおり読める。
- 回答は「まず `question_answers.text` へ原文を保存 → 蒸留でカード整形」の順で行う。
  整形・カード作成に失敗しても質問は `open` のまま、回答 (`cardId: null`) は残り、
  同じ回答を再送すると同じ answer id でカード化を再試行する。未完了の回答がある間は
  別の回答での上書きと質問の却下を **409** にする。作られたカードの `sourceRef` は
  `interview:<questionId>#<answerId>`、`confidence` は 1.0、象限とカテゴリーは
  質問から継承する。

### 同時に動かす数

- C++ 版は、LLM と埋め込みを待つ呼び出し (カードの追加と中身の訂正、質問への回答、席の提案づくり) を、合わせて同時に 2 本まで動かす。
  3 本目は待たせずに 503 で断る。少し待って出し直せば通る。退役・置き換えなど記録だけの訂正と、読む呼び出しは断らない。

### ブラウザ経由の防御 (全 endpoint に適用)

- **CORS ヘッダを一切返さない** (`Access-Control-Allow-*` を付けるミドルウェアを
  追加しないこと。preflight 用の OPTIONS ハンドラも持たない)。
- 更新系 (POST / PATCH / PUT) は `Content-Type: application/json` 必須。
  media type が違えば **415** (単純フォーム送信を弾く)。パラメータ付き
  (`; charset=utf-8`) は許容。
- `Origin` ヘッダがある場合、loopback origin または `server.allowedOrigins` に
  完全一致する origin だけを許可し、それ以外は **403**。ワイルドカードや
  サブドメイン一致は行わない。`Origin` なしのリクエスト (CLI・MCP・hook) は
  従来どおり通る (`SPEC-GENIUS-HTTP-ORIGIN-BOUNDARY`)。
- 非活性化は独立した 2 系統。UI もパネルを分ける:
  - **Supersede** (置換あり): 「既存カード ID で置換」「新規カードを作って置換」
    「置換リンクの解除」の 3 操作。
  - **Retire** (置換なし): 「Retire (no replacement)」「Un-retire (reactivate)」の
    2 操作 = `PATCH { retired }`。
  - 両者は共存可能 (retire 済みを後から supersede する等)。retire 済みカードは
    一覧・詳細でバッジ + 減光表示し、一覧の `Include retired` で表示切替する。

## CLI

```
genius query "<text>" [--domain work|hobby] [--visibility public|sensitive] [--categories a,b] [-k 8]
genius ingest [--sources memory,review] [--tier2 [--budget-files 500]] [--allow-missing] [--retry-failed]
# --budget-files は --tier2 と組でのみ指定可。未指定 = 上限なし (全未読ファイル)
# --retry-failed は未解決の失敗文書だけを再処理する (--budget-files と併用不可)
genius stats
genius reembed --model <name>   # モデル移行バッチ
genius categorize --missing     # category NULL のカードを安価パスで分類する backfill
genius feedback <cardId> <great|good|poor|not-in-case> [--note <text>] [--source <name>] [--query-id <id>]
genius outcome set <cardId> --verdict match|mismatch --adopted <text> --result <text> --by <id>
genius outcome get <cardId>
genius outcome stats [--seat <seat>] [--from <iso|ms>] [--to <iso|ms>]
genius outcome followup         # 「結果は?」の配信と返信取り込みを 1 回回す
genius seats propose [--limit 100]
genius seats list [--status proposed|confirmed|rejected]
genius seats confirm <cardId> [--seat <seat>|none] --by <id>
genius seats reject <cardId> --by <id>
genius migrate-data --from <genius.db>   # C++ 版だけ。Node 版の DB を空の GENIUS_DATABASE_URL (PostgreSQL) へ移す (spec/plan/cpp-port-cutover.md 3 章)
```

C++ 版 (`native/`) だけのコマンド:

```
genius serve                    # HTTP サーバ (PostgreSQL)
genius outcome propose [--card <id> | --limit <n>]   # 行動ログから outcome の案を作る
genius outcome proposals [--status proposed|confirmed|rejected] [--limit 50] [--offset 0]
genius outcome confirm|reject <cardId> --by <id>
genius outcome correct <cardId> --verdict match|mismatch --adopted <text> --result <text> --by <id>
genius eval [--gold eval/gold.jsonl]   # npm run eval と同じ
genius mcp                      # 標準入出力の MCP サーバ (npm run mcp と同じ)
```

`categorize --missing` は再蒸留・再 embedding を行わず、既存カード本文
(situation+judgment) を蒸留 backend の安価パス (sensitiveCheckModel 相当) で
統制語彙 1 値に分類し、進捗を stdout に出す。

## MCP server (stdio)

tool: `genius_query { text, domain?, visibility?: "public", categories?, k? }`。外部モデル文脈への
機微情報混入を防ぐため public 固定で、`sourceRef`・内部 ID・時刻を除く安全 DTO を返す。
`categories` は統制語彙の OR フィルタ (セッションの LLM が自タスクのカテゴリーを渡す —
spec/feature/operations.md §1.3)。

tool: `genius_card_feedback { cardId, rating, queryId?, source?, note? }`。MCP からは public
カードだけを評価でき、HTTP 転送時に `publicOnly: true` を必ず付ける。

## Harness hook (`hooks/genius-supply.mjs`)

stdin はプレーンテキスト prompt (後方互換) に加えて JSON
`{"prompt": "...", "categories": ["..."]}` も受け付ける。JSON object として
パースできて形が不正な場合はエラー (無言でプレーンテキスト扱いしない)。

## 設定 — genius.config.json (gitignore, ローカル正本)

`genius.config.example.json` をコミットし、実体はローカルにコピーして使う。
loader は「example しか無い場合は起動エラー + コピー手順を表示」(無言
フォールバック禁止)。env override 許容 (`GENIUS_PORT` 等)、既定値はファイル。

```jsonc
{
  "port": 4230,
  "server": {
    "bindHost": "127.0.0.1", // loopback 以外は前段のアクセス制御が必須
    "allowedOrigins": []      // loopback 以外に許可する browser origin の完全一致リスト
  },
  "dataDir": "./data",
  "embedding": {
    "baseUrl": "http://127.0.0.1:11434",
    "model": "bge-m3",
    "dim": 1024,
    "numGpu": null, // null = Ollama 既定。0 = 明示的 CPU 実行
    "keepAlive": null // 例 "30m"。null = Ollama 既定 (5分)。broken GPU 環境で
                       // モデルがアンロードされるたびの再ロード遅延を避けたい時に設定
  },
  "distill": {
    "backend": "claude-cli",            // "claude-cli" | "ollama"
    "model": "haiku",
    "sensitiveCheckModel": "haiku",
    "ollamaModel": "gemma4:12b"          // backend=ollama 時
  },
  "notify": {
    "concordiaBaseUrl": null    // 失敗 run (failed / completed-with-errors) の通知先
                                 // Concordia base URL。loopback のみ許可。
                                 // null = 通知無効 (起動時に 1 行明示)
  },
  "feedback": {
    "minimumPoor": 3,
    "poorRatio": 0.6
  },
  "outcome": {
    "followupEnabled": true,
    "followupDelayDays": 14,  // 判断からこの日数で「結果は?」を出す
    "followupWindowDays": 7,  // delay + この日数より古い判断には訊かない
    "maxPerRun": 3
  },
  "cardGroupCache": {
    "hotThreshold": 2,        // 同じ一覧条件を保存し始める参照回数
    "maxEntries": 64          // 保存結果と参照回数それぞれの LRU 上限
  },
  "sources": {
    "memoryDir": null,          // 例 C:/Users/<user>/.claude/projects/<proj>/memory
    "sessionLogsDir": null,     // 例 E:/Document/Ars/session-logs
    "channelArchivesDir": null, // 例 E:/Document/Ars/Concordia/logs/channel-archives
    "reviewDir": null,          // 例 E:/Document/Ars/Review
    "claudeProjectsDir": null,  // Tier2: C:/Users/<user>/.claude/projects
    "codexSessionsDir": null,   // Tier2: C:/Users/<user>/.codex/sessions
    "memoriaBaseUrl": null      // 例 http://127.0.0.1:5180
  }
}
```

- `null` のソースは無効。ingest 指定時は明示エラー (`--allow-missing` でのみ
  スキップ+警告出力)。

- `claude-cli` の `distill.model` と `distill.sensitiveCheckModel` には Claude の役割名
  (`opus`、`sonnet`、`haiku`、`fable`) または明示的なモデル ID を指定できる。
  役割名は CLI 呼び出しごとに Lapilli の one-shot が Concordia の対応表を使って解決し、
  明示的な ID はそのまま渡す。対応表のパスは `LUDIARS_MODEL_ROLES_FILE` で指定できる。
  Actio: `actio:247f17b2-6472-4a2e-a05c-b2b4d130b95a`。
- 個人絶対パスをソースコードへハードコードしない (HARNESS 地雷ルール)。
- `GENIUS_BIND_HOST` と `GENIUS_ALLOWED_ORIGINS` (カンマ区切り) で `server` を
  override できる。origin の空要素・path・query・fragment・資格情報・非 HTTP(S) scheme は
  起動時に拒否する。
- `GENIUS_EMBEDDING_NUM_GPU` で `numGpu` を明示 override できる。自動 CPU
  フォールバックは行わない。
- `GENIUS_NOTIFY_CONCORDIA_BASE_URL` で `notify.concordiaBaseUrl` を override できる。
  通知 payload は run id・ソース名・失敗件数・エラー種別/メッセージ要約・
  ソース相対パスのみ。文書本文・カード本文・絶対パスは載せない
  (spec/feature/operations.md §4)。
- `GENIUS_CONCORDIA_CLIENT_TOKEN` (C++ 版だけ、環境変数だけ) があれば、通知を C++ 版の
  Concordia の `POST /v1/notices` へ送る。無ければ今までどおり `POST /v1/chat`。
- `GENIUS_EMBEDDING_KEEP_ALIVE` で `keepAlive` を明示 override できる
  (Ollama `keep_alive`)。GPU 自動検出が壊れたホストでモデルがアンロード
  された後の再ロードが GPU 経路をまず試みて数秒〜十数秒詰まる事例を確認済み
  (spec/feature/clone-db.md セクション 6)。運用ではモデル常駐を保つ値を推奨。
