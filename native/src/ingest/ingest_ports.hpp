// Domain: ingest-pipeline
#pragma once
//IngestService が使う口 (src/ingest/ingest-contracts.ts のインタフェースの部分)
//  run はそれぞれ自分のスレッドで走り、source が重ならない run は同時に走る。なので口の実装は、別々のスレッドから同時に
//  呼ばれてもよいものにする (PostgreSQL の store は呼び出しごとに pool から接続を借りる)。リーダだけは例外で、1 つの source
//  を同時に読む run は 1 本しかない (IngestService が重なりを断る) ので、同じリーダが同時に呼ばれることは無い
#include <optional>
#include <string>
#include <vector>

#include "distill/distillation_service.hpp"
#include "ingest/ingest_types.hpp"
#include "ingest/ingest_run_follower.hpp"
#include "readers/source_reader.hpp"

namespace gn::ingest {

class IngestStateStore {
public:
	virtual ~IngestStateStore() = default;
	virtual std::optional<readers::ReaderCursor> get(const std::string& source) = 0;
	virtual void set(const std::string& source, const readers::ReaderCursor& cursor) = 0;
};

class IngestRunStore {
public:
	virtual ~IngestRunStore() = default;
	virtual IngestRunRecord create(const std::vector<std::string>& sources) = 0;
	//running の run に文書ごとの進み具合を書く。finish / fail まで待つと、外から見て run が止まって見える
	//(spec/feature/operations.md §11、SPEC-GENIUS-INGEST-RUN-PROGRESS)
	virtual void progress(const std::string& id, const IngestTotals& totals) = 0;
	//status は "completed" | "completed-with-errors"
	virtual void finish(const std::string& id, const IngestTotals& totals, std::string_view status, std::int64_t failed_documents,
		const std::optional<IngestElegantiaStats>& elegantia) = 0;
	//failed_documents は必須 (隔離した件数を黙って 0 に落とさない)
	virtual void fail(const std::string& id, const IngestTotals& totals, const std::string& error, std::int64_t failed_documents) = 0;
	virtual std::optional<IngestRunRecord> get(const std::string& id) = 0;
	//finished_at の無い run のうち active に無いものを、理由 error の failed で閉じ、その id を始まった順に返す。
	//件数はそれまでの進み具合を残し、failedDocuments は ingest_failures に記録した件数にする
	virtual std::vector<std::string> fail_unfinished(const std::vector<std::string>& active, const std::string& error) = 0;
};

//失敗した文書の記録。文書ごとに先へ進むと cursor が失敗した文書を追い越すので、cursor と別にここへ残し --retry-failed の
//入力にする。本文は残さない (spec/feature/operations.md §4)。sources が空なら全部の source
class IngestFailureStore {
public:
	virtual ~IngestFailureStore() = default;
	virtual void record(const IngestFailureInput& failure) = 0;
	virtual void resolve(const std::string& source, const std::string& locator) = 0;
	virtual std::vector<IngestFailureRecord> list_unresolved(const std::vector<std::string>& sources = {}) = 0;
	virtual std::int64_t count_unresolved(const std::vector<std::string>& sources = {}) = 0;
};

class IngestLogger {
public:
	virtual ~IngestLogger() = default;
	virtual void append(const IngestLogEntry& entry) = 0;
};

//run の末尾で outbox の Elegantia への登録を流す (spec/feature/elegantia-route.md)。1 件ずつの失敗は outbox に残して
//件数で返す。投げるのは outbox が読めないなどの異常で、ingest の結果は覆さない (警告とログに残す)
class IngestElegantiaRoute {
public:
	virtual ~IngestElegantiaRoute() = default;
	virtual IngestElegantiaStats flush() = 0;
};

//run の後の処理 (spec/feature/active-questioning.md §5)。投げても ingest の結果は覆さない
class IngestCompletionHook {
public:
	virtual ~IngestCompletionHook() = default;
	//status は "completed" | "completed-with-errors"。follower は nullptr でもよい。cancelled で止められたら残りの処理を飛ばす
	virtual IngestRunQuestions on_run_completed(std::string_view status, IngestRunFollower* follower) = 0;
};

class IngestRunNotifier {
public:
	virtual ~IngestRunNotifier() = default;
	//届かない・2xx でないなら投げる (通知を握りつぶさない)
	virtual void notify_run_outcome(const IngestRunNotification& notification) = 0;
};

class ReaderResolver {
public:
	virtual ~ReaderResolver() = default;
	//設定されていなければ nullptr。返したリーダは IngestService より長く生きる
	virtual readers::SourceReader* resolve(const std::string& source) = 0;
};

class DocumentDistiller {
public:
	virtual ~DocumentDistiller() = default;
	virtual distill::DistillationResult distill(const readers::SourceDocument& document) = 0;
};

}
