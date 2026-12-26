// Domain: ingest-pipeline
#pragma once
//ingest の run・失敗・通知・ログの型 (src/ingest/ingest-contracts.ts の値の部分)
#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace gn::ingest {

//distill_runs.notes の status (IngestRunStatus)
inline constexpr std::string_view RUN_RUNNING = "running";
inline constexpr std::string_view RUN_COMPLETED = "completed";
inline constexpr std::string_view RUN_COMPLETED_WITH_ERRORS = "completed-with-errors";
inline constexpr std::string_view RUN_FAILED = "failed";
inline constexpr std::array<std::string_view, 4> RUN_STATUSES = { RUN_RUNNING, RUN_COMPLETED, RUN_COMPLETED_WITH_ERRORS, RUN_FAILED };

//プロセスが落ちて終わりを書けなかった run の error (SPEC-GENIUS-INGEST-RUN-INTERRUPTED)
inline constexpr std::string_view RUN_ERROR_INTERRUPTED = "Ingest failed: interrupted";
//頼んだサービスが取り消した run の error。作ったカードは残る
inline constexpr std::string_view RUN_ERROR_CANCELLED = "Ingest failed: cancelled";

//ingest_failures.error_kind の統制語彙 (定数は failure_classification.hpp)
bool is_ingest_error_kind(std::string_view value);

struct IngestOptions {
	std::optional<std::vector<std::string>> sources;
	std::optional<bool> tier2;
	std::optional<std::int64_t> budget_files;
	std::optional<bool> allow_missing;
	//ingest_failures の未解決の文書だけを、cursor と関係なく読み直す (spec/feature/operations.md §4)
	std::optional<bool> retry_failed;
};

struct IngestTotals {
	std::int64_t files_processed = 0;
	std::int64_t cards_created = 0;
	std::int64_t cards_merged = 0;
	std::int64_t skipped = 0;

	bool operator==(const IngestTotals&) const = default;
};

//run の末尾の Elegantia への登録の件数 (spec/feature/elegantia-route.md §5)
struct IngestElegantiaStats {
	std::int64_t registered = 0;	//登録できた件数 (登録済みで 200 が返ったものを含む)
	std::int64_t failed = 0;		//判定か送信に失敗した件数。outbox に残り次の ingest で再試行する

	bool operator==(const IngestElegantiaStats&) const = default;
};

struct IngestRunRecord {
	std::string id;
	std::vector<std::string> sources;
	std::string status;
	IngestTotals totals;
	std::int64_t failed_documents = 0;	//文書ごとに隔離した失敗の件数。0 なら completed、1 以上なら completed-with-errors
	std::optional<IngestElegantiaStats> elegantia;	//null = 連携が無効・flush の前に終わった・連携の前の run
	std::int64_t started_at = 0;
	std::optional<std::int64_t> finished_at;
	std::optional<std::string> error;

	bool operator==(const IngestRunRecord&) const = default;
};

struct IngestFailureInput {
	std::string source;
	std::string locator;
	double mtime_ms = 0;	//fs.Stats.mtimeMs と同じ小数の ms
	//リーダだけが使う安定 id。review / memoria の read_document はこれが無いと読めないので --retry-failed のために残す。
	//本文ではなく、source から見たパスか API のパスだけ (§4 の書き写さない決まり)
	std::optional<std::string> native_id;
	std::string run_id;
	std::string error_kind;
	std::string error_message;

	bool operator==(const IngestFailureInput&) const = default;
};

struct IngestFailureRecord : IngestFailureInput {
	std::int64_t failed_at = 0;
	std::optional<std::int64_t> resolved_at;

	bool operator==(const IngestFailureRecord&) const = default;
};

inline constexpr std::string_view FAILURE_SCOPE_SOURCE = "source";
inline constexpr std::string_view FAILURE_SCOPE_DOCUMENT = "document";

struct IngestRunNotificationFailure {
	std::string source;
	std::string locator;	//source から見たパス。絶対パスは載せない
	std::string error_kind;
	std::string error_message;
	//"source" = list_documents など source ごとの失敗。ingest_failures に無いので --retry-failed では拾えず、読み直しは
	//普通の run になる。"document" = ingest_failures に記録済み
	std::string scope{ FAILURE_SCOPE_DOCUMENT };

	bool operator==(const IngestRunNotificationFailure&) const = default;
};

//run の後に走った質問の生成の結果 (spec/feature/active-questioning.md §5)
struct IngestRunQuestions {
	std::int64_t created = 0;
	std::int64_t open_count = 0;

	bool operator==(const IngestRunQuestions&) const = default;
};

//run が failed / completed-with-errors で終わったとき、または質問を作ったときの通知。
//載せてよいのは run id・source の名前・失敗の件数・失敗の種類と要約・source から見たパスだけ (§4)
struct IngestRunNotification {
	std::string run_id;
	std::string status;	//"failed" | "completed" | "completed-with-errors"
	std::vector<std::string> sources;
	std::int64_t failed_documents = 0;
	std::int64_t unresolved_failures = 0;
	std::vector<IngestRunNotificationFailure> failures;
	std::optional<std::string> error;	//run 全体を止めた失敗 (failed のときだけ。分類だけを残した文面)
	std::optional<IngestRunQuestions> questions;	//質問の生成が走らなかったら null

	bool operator==(const IngestRunNotification&) const = default;
};

//logs/ingest.jsonl の 1 行の event
inline constexpr std::array<std::string_view, 14> INGEST_LOG_EVENTS = {
	"run-started", "source-started", "document-started", "source-skipped", "source-failed", "document-completed",
	"document-skipped", "document-failed", "run-completed", "run-completed-with-errors", "run-failed", "notify-failed",
	"elegantia-flushed", "elegantia-failed",
};

struct IngestLogEntry {
	std::string at;	//new Date(clock()).toISOString()
	std::string run_id;
	std::string source;
	std::string event;
	std::optional<std::string> reason;
	IngestTotals totals;
	std::optional<std::string> source_ref;
	std::optional<std::string> error_kind;
	std::optional<IngestElegantiaStats> elegantia;

	bool operator==(const IngestLogEntry&) const = default;
};

//Node 版の JSON.stringify(entry) と同じ並びと綴り (at, runId, source, event, reason?, filesProcessed, cardsCreated,
//cardsMerged, skipped, sourceRef?, errorKind?, elegantia?)
std::string ingest_log_line(const IngestLogEntry& entry);

}
