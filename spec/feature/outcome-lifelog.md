# 行動ログから判断の outcome を確かめる (案)

status: design (2026-12-14 承認、未実装)
親: `judgment-outcome.md` (outcome の記録・「結果は?」の後日配信・席別の一致率)
関連: `spec/plan/cpp-port.md` (決まったこと「outcome の確かめ方」)・`clone-db.md` (Memoria の読み取り)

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

- **Discord (genius チャンネル)**: 今の「結果は?」の投稿に、案の verdict・確からしさ・根拠の種類と日付だけを添える
  (例: 「案: 一致 (0.8) — 根拠: コミット 3 件 (12/02〜12/05)、タスク完了 1 件」)。行動ログの本文
  (コミットの題・依頼の文) は Discord に出さない (Concordia 経由で外へ出るため)。
  - 返信 `確定` → 案のとおり outcome にする。
  - 返信が今の書式 (`一致` / `不一致` + 結果) → 人の書いた内容で outcome にし、案は `rejected`。
  - 返信 `却下` → outcome は空のまま、案は `rejected` (後で手で書ける)。
- **CLI / API** (本文を見られるのは loopback の内側だけ):
  `genius outcome proposals [--status]`・`genius outcome confirm <cardId> --by <id> [--verdict …] [--adopted …] [--result …]`・
  `genius outcome reject <cardId> --by <id>`、`GET /api/clone/outcome-proposals`・`POST /api/clone/outcome-proposals/:id/decision`。
- 確定すると `card_outcomes` に書く。`recorded_via` は確定した経路 (`discord` / `cli` / `api`)。CHECK の語彙は変えない。
- 確定済みのカードに後から outcome を書き直すのは今と同じ (`PUT /cards/:id/outcome`)。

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

## 9. 決めること (実装の前)

1. **どこに実装するか**: C++ 版だけ (PostgreSQL の版 14 として、W4b の後の段) を勧める。Node 版は W6 で止まるので、
   SQLite と Node に二重に作らない。急ぐなら Node 版に先に入れ、C++ へ移す。
2. ~~**hobby のカード**: 位置・訪問・食事も読むか~~ → 決定 (2026-12-14): 全部のカードで、読める行動ログは全部読む (§3)。処理はローカルだけ。
3. **Discord に出す根拠の粒度**: 種類と日付だけ (案) か、public カードならコミットの題も出すか。
4. 既定値: 証拠は判断日から 14 日、上位 30 件、類似度 0.35、確からしさの下限なし (unknown 以外は全部案にする)。

## 10. 受け入れ条件

- 行動ログの本文・Memoria の応答は外部の API (claude-cli・外部の埋め込み・Discord) へ出ない。テストは偽の Memoria と偽の Ollama で
  「外へ出る呼び出しが無い」ことを確かめる。
- 根拠が無いカードには案ができず、outcome も書かれない。
- 案は人が確定するまで `card_outcomes` に入らない。確定・修正・却下がそれぞれ記録される。
- 設定が ollama 以外なら起動時に ConfigError。
