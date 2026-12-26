// Domain: ingest-pipeline
#pragma once
//ingest の run (src/ingest/ingest-service.ts)
//  start は run を記録してすぐ返し、run はそれぞれ自分のスレッドで走る (Node 版の Promise に当たる)。source が重なる run は
//  同時に走らせない。文書ごとの失敗は ingest_failures に隔離して先へ進め、source ごとの失敗 (list_documents など) もその source
//  だけを失敗にして run は続ける。run の後に Elegantia の outbox を流し、質問の生成の hook を回し、必要なら通知する。
//  どれも失敗しても run の status は覆さない。進みを見る相手 (ingest_run_follower.hpp) を付けた run は、source を並べて進められる。口の実装は別々のスレッドから同時に呼ばれてもよいものにする (ingest_ports.hpp)。
//  デストラクタは走っている run が終わるのを待つ
#include <chrono>
#include <cstddef>
#include <exception>
#include <future>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "clock/now_ms.hpp"
#include "ingest/bounded_reader_calls.hpp"
#include "ingest/ingest_options.hpp"
#include "ingest/ingest_ports.hpp"
#include "ingest/ingest_run_follower.hpp"
#include "log/warning_sink.hpp"

namespace gn::ingest {

struct IngestServiceDependencies {
	clock::Clock clock;
	DocumentDistiller& distiller;
	IngestFailureStore& failures;
	IngestLogger& logger;
	IngestRunNotifier* notifier;	//nullptr = 通知なし (設定で明示)。失敗した run を Concordia の chat へ知らせる
	IngestCompletionHook* completion_hook;	//nullptr = 質問の生成を配線しない。run の後の処理 (Q8)
	IngestElegantiaRoute* elegantia_route;	//nullptr = Elegantia と連携しない (設定で明示)。run の末尾で outbox を流す
	ReaderResolver& readers;
	IngestRunStore& runs;
	IngestStateStore& state;
	log::WarningSink warning_sink;
	//リーダの呼び出しの上限 (SPEC-GENIUS-INGEST-READER-IO-TIMEOUT)。Node 版と同じ 120 秒 / 60 秒。テストだけが縮める
	std::chrono::milliseconds reader_list_timeout{ 120'000 };
	std::chrono::milliseconds reader_read_timeout{ 60'000 };
};

// Thread-safety: thread-safe。run は別のスレッドで動く。破棄は走っている run が終わるまで待つ (run の中から破棄しない)。
class IngestService {
public:
	explicit IngestService(IngestServiceDependencies dependencies);
	~IngestService();
	IngestService(const IngestService&) = delete;
	IngestService& operator=(const IngestService&) = delete;

	//指定の誤り・設定されていない source は IngestValidationError。走っている run と重なる source は IngestSourceBusyError
	//follow を渡すと、進みを伝え、止める合図に従い、終わりを Concordia へは知らせない
	IngestRunRecord start(const IngestOptions& options, IngestFollow follow = {});
	//start が断るものを、始めずに同じ例外で断る
	void check(const IngestOptions& options);
	std::optional<IngestRunRecord> status(const std::string& id);
	std::int64_t unresolved_failures(const std::vector<std::string>& sources = {});
	//run が終わるのを待って記録を返す。知らない run なら std::runtime_error。run の後始末そのものが投げたらそれを投げ直す
	IngestRunRecord wait(const std::string& id);
	void wait_for_idle();
	//前のプロセスが running のまま残した run を failed (interrupted) で閉じ、記録と通知を出して件数を返す。このプロセスが始めた
	//run には触れない。同じ DB の別の genius が動いていないと分かってから (= 待ち受けのポートを取ってから) 1 度だけ呼ぶ
	std::size_t close_interrupted_runs();

private:
	using ReaderMap = std::map<std::string, readers::SourceReader*>;

	struct Run;

	ReaderMap resolve_readers(const NormalizedIngestOptions& options);
	void assert_free(const std::vector<std::string>& sources) const;	//mutex_ を持って呼ぶ
	void report_interrupted(const std::string& run_id);
	void run_safely(Run& run);
	void run_sources(Run& run);
	void run_source(Run& run, const std::string& source);
	void ingest_source(Run& run, const std::string& source, readers::SourceReader& reader);
	void retry_source(Run& run, const std::string& source, readers::SourceReader& reader);
	//読み終えた数を返す。止める合図が出たら途中でやめる
	std::size_t process_documents(Run& run, const std::string& source, readers::SourceReader& reader,
		const std::vector<readers::SourceDocumentDescriptor>& documents);
	void process_document(Run& run, const std::string& source, readers::SourceReader& reader, const readers::SourceDocumentDescriptor& descriptor);
	void isolate_document_failure(Run& run, const std::string& source, const readers::SourceDocumentDescriptor& descriptor, std::exception_ptr error);
	void end_run(Run& run, const std::optional<std::string>& error);
	std::optional<IngestRunQuestions> run_completion_hook(Run& run, std::string_view status);
	std::optional<IngestElegantiaStats> flush_elegantia(Run& run, const std::string& source);
	void notify_outcome(const std::string& run_id, std::string_view status, const std::vector<std::string>& sources,
		const std::vector<IngestRunNotificationFailure>& failures, const std::optional<std::string>& error,
		const std::optional<IngestRunQuestions>& questions);
	IngestLogEntry log_entry(const std::string& run_id, const std::string& source, const IngestTotals& totals, std::string_view event,
		std::optional<std::string> reason = std::nullopt) const;

	IngestServiceDependencies deps_;
	BoundedReaderCalls reader_calls_;
	std::mutex mutex_;
	std::map<std::string, std::shared_future<void>> active_;
	std::set<std::string> active_sources_;
};

}
