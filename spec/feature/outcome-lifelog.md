# 行動ログから判断の outcome を確かめる (案)

status: 実装済み (C++ 版だけ、W4c、2026-12-24。HTTP の経路は W5a、CLI は W5b)。設計は 2026-12-14 承認、2026-12-15 §9 確定。実装で決めた細部は §11
親: `judgment-outcome.md` (outcome の記録・「結果は?」の後日配信・席別の一致率)
関連: `spec/plan/cpp-port.md` (決まったこと「outcome の確かめ方」)・`clone-db.md` (Memoria の読み取り)

Traceability ID: `SPEC-GENIUS-OUTCOME-LIFELOG` {#SPEC-GENIUS-OUTCOME-LIFELOG}

## 1. 目的

今の outcome は判断者が自分で書く (Discord の返信・API・CLI)。書かれないカードが多いと一致率の母数が
育たない。Memoria は行動ログ (コミット・コーディングエージェントへの依頼・タスクの開閉・作業時間) を
取っているので、**判断の後に実際に何が起きたかを行動ログから集め、一致・不一致の案を出し、人が確定する**。

- 案を作るのは AI、outcome にするのは人 (席タグの「提案 → 確定」と同じ形、`judgment-outcome.md` §4)。
- 行動ログは機微な情報なので、**判定はローカルの LLM だけで行い、本文を外へ出さない**。
- 読み取れないときは案を出さない。推測で verdict を埋めない (`judgment-outcome.md` §3.3 と同じ規則)。

## 2. 全体の流れ

```
判断 (カードの created_at)
  │  outcome.followupDelayDays (既定 14 日) 経過
  ▼
[1] 証拠を集める   Memoria の行動ログ (期間 = 判断日 〜 判断日 + delay、§3)
  ▼
[2] 絞る           ローカルの埋め込み (Ollama) でカードに近い出来事だけを残す (§4)
  ▼
[3] 案を作る       ローカルの LLM (Ollama) が {verdict, 採用した判断, 実際の結果, 根拠} を返す (§5)
  │                 match / mismatch / unknown。unknown は案にしない
  ▼
[4] 人が確定する   「結果は?」の配信に案を添える。返信・CLI・API で確定 / 修正 / 却下 (§6)
  ▼
card_outcomes に書く (今と同じ表。確定した経路が recorded_via)
```

[1]〜[3] は ingest の後処理で、「結果は?」の配信の直前に回す (同じ対象・同じ窓)。手動は
`genius outcome propose [--card <id>] [--limit N]`。

## 3. 集める行動ログ

Memoria の loopback の API を GET だけで読む (読み手は既存の Memoria リーダと同じ制限: loopback・リダイレクト禁止・時間切れ)。

| 種類 | Memoria の API | 使い方 |
|---|---|---|
| 出来事 | `/api/activity/events?date=YYYY-MM-DD&kind=…` (ページ送り) | `git_commit`・`claude_code_prompt`・`codex_prompt`・`gemini_prompt`・`task_created`・`task_done`・`task_updated` |
| 作業時間 | `/api/activity/work-time?date=` | 期間中にどのリポジトリ・アプリへ時間を使ったか (要約の数値だけ) |
| タスク | `/api/tasks` (既存のリーダが読むもの) | 判断に関係するタスクが閉じたか |
| Discord の動き | `/api/activity/events?date=&kind=discord_message\|discord_presence\|discord_voice\|discord_reaction` | 期間中の発言・通話・反応の量と日付 (本文は読んでも案には出さない) |
| アプリ・ゲーム | `/api/activity/apps`・`/api/activity/games` | 期間中に使ったアプリ・遊んだゲームと時間 |
| ブラウジング | `/api/worklog/browsing`・`/api/worklog/server-events` | 期間中に見たサイトの種類・作業の出来事 |
| 位置・訪問 | `/api/locations/days`・`/api/locations`・`/api/visits/*` | 期間中に行った場所 (訪問先の名前と日付) |
| 食事 | `/api/meals?from=&to=` | 期間中の食事の記録 (生活の判断の結果を見る) |
| 傾向 | `/api/trends/*` | 判断の前後で数値の傾向が変わったか |

- 期間は判断日 (カードの `created_at`) から `followupDelayDays` 日後まで。日ごとに読む。
- **読める行動ログは全部読む** (2026-12-14 決定: 「可能な限り読む」)。カードの domain を問わない。
  ただし処理はいつもローカルだけ: 照合はローカルの埋め込み (Ollama)・判定はローカル LLM。行動ログの
  内容は claude-cli・外部の API・Discord へ出さない (§10)。
- Memoria にその API が無い・その日のデータが無いときは、その種類を飛ばし、飛ばした種類を案に書く
  (黙って減らさない)。API がエラーを返したときは案づくり全体を失敗にする。
- 位置は生の座標を案に残さない (訪問先の名前と日付だけ)。Discord はメッセージ本文を案に残さない
  (種類と日付だけ)。
- 集めた出来事は保存しない。案に残すのは出来事の種類・日付・Memoria 側の id だけ (§5.2)。

## 4. 絞り込み

1 枚のカードに 2 週間分の出来事を全部渡すと、関係の無いもので埋まる。

- カードの `situation` と `judgment` の埋め込みと、出来事のテキスト (コミットの題・依頼の頭・タスクの題) の埋め込みの
  コサイン類似度で上位 `outcome.lifelog.maxEvidence` (既定 30) 件を残す。
- 埋め込みは既存のローカルの Ollama (`embedding.*`) を使う。外部の埋め込み API は使わない (CLAUDE.md の規則)。
- 類似度が `outcome.lifelog.minSimilarity` (既定 0.35) 未満しか無ければ、LLM を呼ばずに unknown にする。

## 5. 案を作る

### 5.1 LLM

- backend は **`ollama` に固定** (`outcome.lifelog.model`)。`claude-cli` (サブスク・API) は、個人の蒸留では
  使ってよいと決めたが、行動ログには使わない。設定が ollama でなければ起動時に ConfigError
  (黙って claude-cli へ流さない)。
- 出力は JSON 1 つ: `{verdict: "match"|"mismatch"|"unknown", adoptedDecision, actualResult, evidence: [index…], confidence}`。
  既存の json-completion (取り出し・検証・頼み直し) を使う。
- 指示: 「カードの判断どおりに進んだか」を、根拠の出来事の番号付きで答える。根拠が無ければ unknown。
  `adoptedDecision` は出来事から読み取れる範囲で書く。読み取れなければカードの judgment。

### 5.2 保存 (新しい表 `card_outcome_proposals`)

| 列 | 意味 |
|---|---|
| `card_id` | 主キー。1 枚に 1 つ (作り直しは上書き、確定済みは作り直さない) |
| `verdict` | `match` / `mismatch` (unknown は行を作らない) |
| `adopted_decision` / `actual_result` | LLM の案 (1〜16384 文字、`card_outcomes` と同じ上限) |
| `evidence` | JSON 配列。`{kind, date, memoriaId}` だけ。出来事の本文は残さない |
| `confidence` | 0〜1 |
| `model` | 使ったモデル名 |
| `status` | `proposed` / `confirmed` / `rejected` (席の提案と同じ CHECK の形) |
| `decided_by` / `decided_at` | 確定・却下した人と時刻 |
| `created_at` | |

`unknown` の件数は `distill_runs` と同じ形の実行記録 (件数だけ) に残し、提案の表には入れない。

## 6. 確定

確定の入口は **通知先を選ばない API** にする (2026-12-15 決定)。Discord はその API の使い手の 1 つで、
Discord 専用の経路・書式を Genius の中に作らない。

### 6.1 API (loopback)

- `GET /api/clone/outcome-proposals?status=proposed` → 案の一覧。1 件は
  `{cardId, verdict, confidence, adoptedDecision, actualResult, evidenceSummary, evidence, model, status, createdAt}`。
  - `evidenceSummary`: 種類ごとの件数と期間だけ (`[{kind, count, firstDate, lastDate}]`)。外へ転送してよいのはこれと
    verdict・confidence だけ。
  - `evidence`: `{kind, date, memoriaId}` の配列 (§5.2)。本文は持たない。詳しく見たい使い手は loopback の内側から
    Memoria を `memoriaId` で引く (Genius は本文を中継しない)。
- `POST /api/clone/outcome-proposals/:cardId/decision` 本文
  `{action: "confirm" | "correct" | "reject", by, via, verdict?, adoptedDecision?, actualResult?}`。
  - `confirm` → 案のとおり outcome にする。`correct` → 人の書いた内容で outcome にし、案は `rejected`。
    `reject` → outcome は空のまま、案は `rejected` (後で手で書ける)。
  - `via` は確定した経路の名前 (`discord` / `cli` / `api` / 今後の使い手)。`card_outcomes.recorded_via` の CHECK の語彙に
    無い値は 400 (黙って `api` に丸めない)。語彙を増やすときは migration で足す。
- 「結果は?」の配信 (`judgment-outcome.md` §3) は案があればこの API の `evidenceSummary` と同じ形を載せる。
  どの通知先へ流すかは配信側の設定で、案の作り方は通知先を知らない。

### 6.2 使い手

- **CLI**: `genius outcome proposals [--status]`・`genius outcome confirm|correct|reject <cardId> --by <id> [...]`
  (中で 6.1 と同じ service を呼ぶ)。
- **Discord (Concordia 経由)**: 6.1 の `evidenceSummary` だけを投稿に使う
  (例: 「案: 一致 (0.8) — 根拠: コミット 3 件 (12/02〜12/05)、タスク完了 1 件」)。返信 `確定` / 今の書式 / `却下` を
  6.1 の `confirm` / `correct` / `reject` に写す。
- そのほかの使い手 (別の通知・画面) も 6.1 だけを使う。

- 確定すると `card_outcomes` に書く。確定済みのカードに後から outcome を書き直すのは今と同じ (`PUT /cards/:id/outcome`)。

## 7. 測る

- 一致率 (`judgment-outcome.md` §5) は今と同じ `card_outcomes` から出す。案は数えない。
- 案の当たり具合: `GET /api/clone/stats/outcome-proposals` で
  `{proposed, confirmed, corrected (verdict を人が変えた), rejected, unknown}`。案の verdict と確定した verdict の
  一致率が低ければ、閾値・モデル・集める種類を見直す。

## 8. 失敗と無効化

- `sources.memoriaBaseUrl` が null、`outcome.lifelog.enabled` が false のどちらかなら作らない。起動時に理由を 1 行出す
  (今の follow-up の無効化と同じ)。
- Memoria・Ollama の失敗は、そのカードの案を作らずに実行記録へ数える (次の回で拾い直す)。outcome は書かない。
- 案ができなくても「結果は?」の配信はいつもどおり出る (案の欄が無いだけ)。

## 9. 決めたこと

1. ~~**どこに実装するか**~~ → 決定 (2026-12-15): C++ 版だけ (PostgreSQL の W4c の時点で次の版として、W4b の後の段 W4c。版 14〜16 は PG-b・W4b-1・W4b-2 が使った)。Node 版には作らず、
   Node 版は撤去する (`spec/plan/cpp-port.md` の W7)。
2. ~~**hobby のカード**: 位置・訪問・食事も読むか~~ → 決定 (2026-12-14): 全部のカードで、読める行動ログは全部読む (§3)。処理はローカルだけ。
3. ~~**Discord に出す根拠の粒度**~~ → 決定 (2026-12-15): Discord に限らない API にする (§6)。外へ転送してよいのは `evidenceSummary` (種類・件数・期間) と verdict・確からしさだけ。
4. ~~既定値~~ → 決定 (2026-12-15): 証拠は判断日から 14 日、上位 30 件、類似度 0.35、確からしさの下限なし (unknown 以外は全部案にする)。

## 10. 受け入れ条件

- 行動ログの本文・Memoria の応答は外部の API (claude-cli・外部の埋め込み・Discord) へ出ない。テストは偽の Memoria と偽の Ollama で
  「外へ出る呼び出しが無い」ことを確かめる。
- 根拠が無いカードには案ができず、outcome も書かれない。
- 案は人が確定するまで `card_outcomes` に入らない。確定・修正・却下がそれぞれ記録される。
- 設定が ollama 以外なら起動時に ConfigError。

## 11. 実装で決めた細部 (W4c)

**設定** (`outcome.lifelog`): `enabled` (既定 `false`。個人の行動ログを読むので、使うと書いたときだけ)・`backend` (`"ollama"` だけ。ほかの値は
ConfigError)・`model` (省略なら `distill.ollamaModel`)・`maxEvidence` (30)・`minSimilarity` (0.35)。Node 版の設定の検証は知らないキーを断るので、
**この節は Node 版を止めてから** 共有の `genius.config.json` に書く。

**集める** (`outcome/lifelog/memoria_lifelog_reader`、Memoria の実物の API に合わせた所):

- 出来事は種類を指定せずに 1 日分を全部読む。Discord は本文を読まず、日ごと・種類ごとの件数にする。位置は `place_name` の付いた点だけを、
  1 日 1 か所 1 件にする。閲覧は URL と題を使わず、ドメインとサイトの種類だけを読む。
- `/api/visits/*` は読まない。Memoria では場所の訪問ではなく web の閲覧の候補で、`unsaved` は読むだけで Memoria が外へページの情報を取りに行く。
- `/api/trends/*` は `work-hours` と `gps-walking` だけを、判断の前と後の 1 日の平均にして読む。`github` は Memoria が外へ問い合わせ、残りは
  期間を区切れない。
- 飛ばした種類は、API が無い (404) ものと、期間中に 1 件も無かったもの。`card_outcome_proposals.skipped_kinds` に残す。
- まとめた数値 (作業時間・Discord の件数など) の `memoriaId` は null。
- 埋め込みは記憶 (`embedding_cache`) を通さない (行動ログの痕跡を DB に残さない)。

**案**: 出来事の番号は 1 から。verdict があっても根拠の番号が 1 つも無ければ unknown にする。

**保存** (PostgreSQL の版 18):

- `decided_verdict` を足した (人の決めた verdict。席の提案の `decided_seat` と同じ役)。§7 の当たり具合をここから数える: `confirmed` は verdict が
  当たっていた案 (`confirm` と、文だけを直した `correct`)、`corrected` は人が verdict を変えた案、`rejected` は捨てた案。
- 実行の記録は run ごとの件数ではなく、`card_outcome_proposal_attempts` に 1 枚の 1 回を 1 行で残す (結果・エラーの型・飛ばした種類・時刻だけ)。
  件数だけでは「失敗したカードは次の回で拾い直し、unknown のカードは繰り返さない」ができない。`unknown` は、unknown と決まって案の無いカードの数。

**回し方**: 対象は「結果は?」と同じ窓の active なカードで、outcome も案も無く、unknown と決まってもいないもの。試した回数の少ない順、同じなら
古い順に `outcome.maxPerRun` 枚。「結果は?」を訊き終えたカードも、案づくりに失敗していれば窓の間は拾い直す。カードを指した作り直しは、unknown と
捨てた案にはできる。人が `confirm`・`correct` で決めた案と、もう outcome のあるカードにはできない。

**確定**: もう outcome のあるカードの案は確定できない (手で書いた outcome を案で上書きしない)。`correct` は 3 つの欄が全部要り、`confirm`・`reject` に
欄を付けたら誤りにする。Discord の `却下` の後も配信は開いたままなので、続けて今の書式で返信すれば記録する。`確定`・`却下` は返信の全体が
その語のときだけ読む。

**CLI** (W5b): `propose` は DB・Memoria・Ollama を直接使い、`proposals`・`confirm`・`correct`・`reject` は動いているサーバの API を叩く。
`propose --card` は案か `null` を、`--card` なしは `proposed`・`unknown`・`failed` の件数を出す (`--card` と `--limit` は一緒に使えない)。無効なら理由を
1 行出して終了コード 1。`correct` は `--verdict`・`--adopted`・`--result` が全部要り、`confirm`・`reject` はどれも受けない。
