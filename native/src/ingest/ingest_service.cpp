// Domain: ingest-pipeline
#include "ingest/ingest_service.hpp"

#include <algorithm>
#include <atomic>
#include <exception>
#include <stdexcept>
#include <utility>

#include "ingest/failure_classification.hpp"
#include "log/exception_type_name.hpp"
#include "readers/batch.hpp"
#include "readers/reader_error.hpp"
#include "text/js_iso_string.hpp"

namespace gn::ingest {
namespace {

IngestTotals skipped_totals() { return { .files_processed = 0, .cards_created = 0, .cards_merged = 0, .skipped = 1 }; }

//TS 版の error.message。std::exception でなければ型が分からないので "unknown"
std::string exception_message(const std::exception_ptr& error) {
	try {
		std::rethrow_exception(error);
	} catch (const std::exception& caught) {
		return caught.what();
	} catch (...) {
		return "unknown";
	}
}

//source ごとの失敗の locator。リーダの契約では source から見たパスだが、通知は絶対パスを載せない約束なので念のため basename へ落とす
std::string source_failure_locator(const std::exception_ptr& error) {
	try {
		std::rethrow_exception(error);
	} catch (const readers::SourceReaderError& reader_error) {
		if (reader_error.locator()) return redact_paths(*reader_error.locator());
	} catch (...) {
	}
	return "<listDocuments>";
}

std::string_view source_failure_kind(const std::exception_ptr& error) {
	try {
		std::rethrow_exception(error);
	} catch (const readers::SourceReaderTimeout&) {
		return SOURCE_TIMEOUT;
	} catch (const readers::SourceReaderError&) {
		return SOURCE_UNREACHABLE;
	} catch (...) {
		return SOURCE_STORE_FAILED;
	}
}

}

IngestService::IngestService(IngestServiceDependencies dependencies) : deps_(std::move(dependencies)) {
	if (!deps_.clock) deps_.clock = clock::now_ms;
	if (!deps_.warning_sink) deps_.warning_sink = log::stderr_warning_sink();
	if (deps_.reader_list_timeout.count() <= 0 || deps_.reader_read_timeout.count() <= 0) {
		throw std::invalid_argument("ingest reader timeouts must be positive");
	}
}

IngestService::~IngestService() {
	std::map<std::string, std::shared_future<void>> active;
	{
		const std::lock_guard lock(mutex_);
		active.swap(active_);
	}
	for (auto& [id, task] : active) task.wait();
}

//走っている run 1 本。source を並べて進める間は、totals と failures を mutex で守る
struct IngestService::Run {
	const IngestRunRecord record;
	const NormalizedIngestOptions options;
	const ReaderMap readers;
	const IngestFollow follow;
	IngestRunFollower& follower;
	const bool told;	//進みを見る相手がいる

	std::mutex mutex;
	IngestTotals totals;
	std::vector<IngestRunNotificationFailure> failures;
	std::string current_source;

	std::string source_now() {
		const std::lock_guard lock(mutex);
		return current_source;
	}
	void fail_with(IngestRunNotificationFailure failure) {
		const std::lock_guard lock(mutex);
		failures.push_back(std::move(failure));
	}
};

void IngestService::assert_free(const std::vector<std::string>& sources) const {
	for (const auto& source : sources) {
		if (active_sources_.contains(source)) throw IngestSourceBusyError("Ingest source already has an active run: " + source);
	}
}

void IngestService::check(const IngestOptions& options) {
	const NormalizedIngestOptions normalized = normalize_ingest_options(options);
	(void)resolve_readers(normalized);
	const std::lock_guard lock(mutex_);
	assert_free(normalized.sources);
}

IngestRunRecord IngestService::start(const IngestOptions& options, IngestFollow follow) {
	const NormalizedIngestOptions normalized = normalize_ingest_options(options);
	ReaderMap readers = resolve_readers(normalized);
	const bool told = follow.follower != nullptr;
	if (!told) follow = { .follower = std::make_shared<IgnoredIngestRun>(), .sources_at_once = 1 };
	const std::lock_guard lock(mutex_);
	assert_free(normalized.sources);
	//終わった run の future を片付ける (run のスレッドの中では消さない: 自分の future を自分で壊すと待ち合わせになる)
	std::erase_if(active_, [](const auto& entry) { return entry.second.wait_for(std::chrono::seconds(0)) == std::future_status::ready; });
	IngestRunRecord run = deps_.runs.create(normalized.sources);
	for (const auto& source : normalized.sources) active_sources_.insert(source);
	active_.emplace(run.id, std::async(std::launch::async, [this, run, normalized, readers = std::move(readers), follow = std::move(follow), told] {
		IngestRunFollower& follower = *follow.follower;
		Run state{ .record = run, .options = normalized, .readers = readers, .follow = follow, .follower = follower, .told = told, .mutex = {}, .totals = {}, .failures = {},
			.current_source = normalized.sources.front() };
		run_safely(state);
	}).share());
	return run;
}

std::optional<IngestRunRecord> IngestService::status(const std::string& id) { return deps_.runs.get(id); }

std::int64_t IngestService::unresolved_failures(const std::vector<std::string>& sources) { return deps_.failures.count_unresolved(sources); }

IngestRunRecord IngestService::wait(const std::string& id) {
	std::optional<std::shared_future<void>> task;
	{
		const std::lock_guard lock(mutex_);
		const auto found = active_.find(id);
		if (found != active_.end()) task = found->second;
	}
	if (task) task->get();
	auto run = deps_.runs.get(id);
	if (!run) throw std::runtime_error("Unknown ingest run: " + id);
	return *run;
}

void IngestService::wait_for_idle() {
	std::vector<std::shared_future<void>> tasks;
	{
		const std::lock_guard lock(mutex_);
		for (const auto& [id, task] : active_) tasks.push_back(task);
	}
	for (auto& task : tasks) task.get();
}

IngestService::ReaderMap IngestService::resolve_readers(const NormalizedIngestOptions& options) {
	ReaderMap readers;
	for (const auto& source : options.sources) {
		readers::SourceReader* reader = deps_.readers.resolve(source);
		if (reader == nullptr && !options.allow_missing) throw IngestSourceMissingError("Ingest source is not configured: " + source);
		if (reader != nullptr && reader->tier() == 2 && !options.tier2) {
			throw IngestValidationError("Tier 2 source requires tier2=true: " + source);
		}
		readers[source] = reader;
	}
	return readers;
}

//@implements SPEC-GENIUS-INGEST-RUN-INTERRUPTED
std::size_t IngestService::close_interrupted_runs() {
	std::vector<std::string> closed;
	{
		//start も同じ錠の中で run を作るので、いま作られた run を取り違えない
		const std::lock_guard lock(mutex_);
		std::vector<std::string> active;
		for (const auto& [id, task] : active_) active.push_back(id);
		closed = deps_.runs.fail_unfinished(active, std::string(RUN_ERROR_INTERRUPTED));
	}
	for (const auto& id : closed) report_interrupted(id);
	return closed.size();
}

//run は閉じ終わっているので、記録や通知の失敗で起動を止めない
void IngestService::report_interrupted(const std::string& run_id) {
	deps_.warning_sink("Ingest run " + run_id + " was left running by an earlier process and is now failed (interrupted)");
	try {
		const auto run = deps_.runs.get(run_id);
		if (!run || run->sources.empty()) return;
		deps_.logger.append(log_entry(run_id, run->sources.front(), run->totals, "run-failed", std::string(RUN_ERROR_INTERRUPTED)));
		if (deps_.notifier == nullptr) return;
		std::vector<IngestRunNotificationFailure> documents;
		for (const auto& failure : deps_.failures.list_unresolved(run->sources)) {
			if (failure.run_id != run_id) continue;
			documents.push_back({ .source = failure.source, .locator = failure.locator, .error_kind = failure.error_kind, .error_message = failure.error_message });
		}
		notify_outcome(run_id, RUN_FAILED, run->sources, documents, std::string(RUN_ERROR_INTERRUPTED), std::nullopt);
	} catch (...) {
		deps_.warning_sink("Failed to report interrupted ingest run " + run_id + ": " + exception_message(std::current_exception()));
	}
}

void IngestService::run_safely(Run& run) {
	const std::string& id = run.record.id;
	const std::vector<std::string>& sources = run.options.sources;
	struct ReleaseSources {
		IngestService& service;
		const std::vector<std::string>& sources;
		~ReleaseSources() {
			const std::lock_guard lock(service.mutex_);
			for (const auto& source : sources) service.active_sources_.erase(source);
		}
	} release{ *this, sources };
	run.follower.run_started(run.record);
	try {
		deps_.logger.append(log_entry(id, sources.front(), run.totals, "run-started"));
		run_sources(run);
		const std::string& final_source = sources.back();
		if (run.follower.stop() == IngestStop::cancelled) {
			const std::string reason(RUN_ERROR_CANCELLED);
			deps_.runs.fail(id, run.totals, reason, static_cast<std::int64_t>(run.failures.size()));
			deps_.logger.append(log_entry(id, final_source, run.totals, "run-failed", reason));
			end_run(run, reason);
			return;
		}
		const std::string status(run.failures.empty() ? RUN_COMPLETED : RUN_COMPLETED_WITH_ERRORS);
		const auto elegantia = flush_elegantia(run, final_source);
		deps_.runs.finish(id, run.totals, status, static_cast<std::int64_t>(run.failures.size()), elegantia);
		deps_.logger.append(log_entry(id, final_source, run.totals, status == RUN_COMPLETED ? "run-completed" : "run-completed-with-errors",
			status == RUN_COMPLETED ? std::nullopt : std::optional<std::string>(std::to_string(run.failures.size()) + " document(s) failed")));
		//質問の生成は ingest の後の処理で、ingest の一部ではない。失敗しても run の status は覆さない (active-questioning.md §5)
		const bool has_tier_one = std::ranges::any_of(sources, [](const std::string& source) { return is_tier_one_source(source); });
		const auto questions = has_tier_one ? run_completion_hook(run, status) : std::nullopt;
		//きれいに終わった run は黙るが、質問を作ったときだけは知らせる (作ったのに誰も知らない状態を作らない)
		if (!run.told && (status == RUN_COMPLETED_WITH_ERRORS || (questions && questions->created > 0))) {
			notify_outcome(id, status, sources, run.failures, std::nullopt, questions);
		}
		end_run(run, std::nullopt);
	} catch (...) {
		//文書ごとの隔離と同じ分類を使い、文面は書き写さず種類だけを残す (run の失敗は source が分かれば足りる)
		const std::string source = run.source_now();
		const std::string safe_message = "Ingest failed: " + classify_ingest_error(std::current_exception()).kind + "; source=" + source;
		try {
			deps_.runs.fail(id, run.totals, safe_message, static_cast<std::int64_t>(run.failures.size()));
		} catch (...) {
			end_run(run, safe_message);
			throw;
		}
		deps_.warning_sink("Ingest run " + id + " failed: " + safe_message);
		try {
			deps_.logger.append(log_entry(id, source, run.totals, "run-failed", safe_message));
		} catch (...) {
			deps_.warning_sink("Failed to write ingest failure log for run " + id + " (" + log::exception_type_name(std::current_exception()) + ")");
		}
		if (!run.told) notify_outcome(id, RUN_FAILED, sources, run.failures, safe_message, std::nullopt);
		end_run(run, safe_message);
	}
}

void IngestService::end_run(Run& run, const std::optional<std::string>& error) {
	std::optional<std::int64_t> unresolved;
	if (run.told) {
		try {
			unresolved = deps_.failures.count_unresolved(run.options.sources);
		} catch (...) {
			deps_.warning_sink("Failed to count the unresolved failures of ingest run " + run.record.id + ": " + exception_message(std::current_exception()));
		}
	}
	run.follower.run_ended(error, unresolved);
}

void IngestService::run_sources(Run& run) {
	const std::vector<std::string>& sources = run.options.sources;
	std::atomic<std::size_t> next{ 0 };
	const auto work = [&] {
		for (std::size_t at = next++; at < sources.size(); at = next++) {
			if (run.follower.stop() == IngestStop::cancelled) return;
			run_source(run, sources[at]);
		}
	};
	std::vector<std::future<void>> others;
	for (std::size_t i = 1; i < std::min(run.follow.sources_at_once, sources.size()); ++i) others.push_back(std::async(std::launch::async, work));
	std::exception_ptr failed;
	const auto keep_first = [&](const auto& wait) {
		try {
			wait();
		} catch (...) {
			next = sources.size();	//ほかの糸に、次の source を始めさせない
			if (!failed) failed = std::current_exception();
		}
	};
	keep_first(work);
	for (std::future<void>& other : others) keep_first([&other] { other.get(); });
	if (failed) std::rethrow_exception(failed);
}

void IngestService::run_source(Run& run, const std::string& source) {
	const std::string& id = run.record.id;
	{
		const std::lock_guard lock(run.mutex);
		run.current_source = source;
	}
	run.follower.source_started(source);
	readers::SourceReader* reader = run.readers.at(source);
	if (reader == nullptr) {
		{
			const std::lock_guard lock(run.mutex);
			run.totals.skipped += 1;
		}
		const std::string reason = "Skipping unconfigured ingest source because allowMissing is enabled: " + source;
		deps_.warning_sink(reason);
		deps_.logger.append(log_entry(id, source, skipped_totals(), "source-skipped", reason));
		run.follower.source_failed(source, SOURCE_MISSING);
		return;
	}
	deps_.logger.append(log_entry(id, source, {}, "source-started"));
	try {
		if (run.options.retry_failed) retry_source(run, source, *reader);
		else ingest_source(run, source, *reader);
	} catch (...) {
		//list_documents など source ごとの失敗で run 全体を落とさない (Memoria #696)。ingest_failures には残さない:
		//文書の locator が無く、--retry-failed が read_document へ渡す descriptor を組み直せないため。通知とログに出し、
		//次の普通の run が同じ source を数え直す
		const std::exception_ptr error = std::current_exception();
		const ClassifiedIngestError classified = classify_ingest_error(error);
		run.fail_with({
			.source = source,
			.locator = source_failure_locator(error),
			.error_kind = classified.kind,
			.error_message = classified.message,
			.scope = std::string(FAILURE_SCOPE_SOURCE),	//ingest_failures に無いので、通知は --retry-failed を案内しない
		});
		run.follower.source_failed(source, source_failure_kind(error));
		deps_.warning_sink("Ingest source failed (run " + id + "): " + source + " — " + classified.kind + ": " + classified.message);
		IngestLogEntry entry = log_entry(id, source, {}, "source-failed", classified.message);
		entry.error_kind = classified.kind;
		deps_.logger.append(entry);
	}
}

void IngestService::ingest_source(Run& run, const std::string& source, readers::SourceReader& reader) {
	const auto cursor = deps_.state.get(source);
	//無指定は「未読を全部」の意味なので、上限を渡さない (operations.md §6)
	readers::ListDocumentsOptions list_options;
	if (reader.tier() == 2 && run.options.budget_files) list_options.budget_files = static_cast<double>(*run.options.budget_files);
	const readers::SourceDocumentBatch batch = reader_calls_.call<readers::SourceDocumentBatch>(source, "listDocuments",
		deps_.reader_list_timeout, [&reader, cursor, list_options] { return reader.list_documents(cursor, list_options); });
	const std::size_t processed = process_documents(run, source, reader, batch.documents);
	if (run.follower.stop() == IngestStop::cancelled) return;
	run.follower.documents_done(source);
	//cursor は失敗した文書を追い越すが、失敗は ingest_failures に残してあり --retry-failed が cursor と関係なく読み直す (§4)
	std::optional<readers::ReaderCursor> next = batch.next_cursor;
	if (processed < batch.documents.size()) {
		next = processed == 0 ? std::nullopt : std::optional(readers::cursor_after_part(source, reader.tier(), batch.documents, cursor, processed));
	}
	if (next) deps_.state.set(source, *next);
	run.follower.cursor_saved(source, next.has_value() && next != cursor);
	run.follower.source_done(source, static_cast<std::int64_t>(batch.documents.size() - processed));
}

void IngestService::retry_source(Run& run, const std::string& source, readers::SourceReader& reader) {
	std::vector<readers::SourceDocumentDescriptor> documents;
	for (const auto& pending : deps_.failures.list_unresolved({ source })) {
		//native_id は review / memoria の read_document が要るので戻す (落とすと retry が必ず source-read-failed になる)
		readers::SourceDocumentDescriptor descriptor;
		descriptor.source = source;
		descriptor.tier = reader.tier();
		descriptor.locator = pending.locator;
		descriptor.mtime_ms = pending.mtime_ms;
		descriptor.native_id = pending.native_id;
		documents.push_back(std::move(descriptor));
	}
	const std::size_t processed = process_documents(run, source, reader, documents);
	if (run.follower.stop() != IngestStop::cancelled) run.follower.source_done(source, static_cast<std::int64_t>(documents.size() - processed));
}

std::size_t IngestService::process_documents(Run& run, const std::string& source, readers::SourceReader& reader,
	const std::vector<readers::SourceDocumentDescriptor>& documents) {
	run.follower.documents_listed(source, static_cast<std::int64_t>(documents.size()));
	std::size_t processed = 0;
	for (const auto& descriptor : documents) {
		if (run.follower.stop() != IngestStop::none) break;
		process_document(run, source, reader, descriptor);
		++processed;
	}
	return processed;
}

void IngestService::process_document(Run& run, const std::string& source, readers::SourceReader& reader,
	const readers::SourceDocumentDescriptor& descriptor) {
	const std::string& id = run.record.id;
	IngestDocumentOutcome outcome;
	try {
		const readers::SourceDocument document = reader_calls_.call<readers::SourceDocument>(source, "readDocument",
			deps_.reader_read_timeout, [&reader, descriptor] { return reader.read_document(descriptor); });
		IngestLogEntry started = log_entry(id, source, {}, "document-started");
		started.source_ref = document.source_ref;
		deps_.logger.append(started);
		const distill::DistillationResult result = deps_.distiller.distill(document);
		outcome.cards_created = result.cards_created;
		outcome.cards_merged = result.cards_merged;
		const bool skipped = result.cards_created == 0;
		{
			//進み具合を書く順が、数えた順と入れ替わらないようにする
			const std::lock_guard lock(run.mutex);
			run.totals.files_processed += 1;
			run.totals.cards_created += result.cards_created;
			run.totals.cards_merged += result.cards_merged;
			if (skipped) run.totals.skipped += 1;
			deps_.runs.progress(id, run.totals);	//SPEC-GENIUS-INGEST-RUN-PROGRESS
		}
		deps_.failures.resolve(source, descriptor.locator);
		IngestLogEntry finished = log_entry(id, source,
			{ .files_processed = 1, .cards_created = result.cards_created, .cards_merged = result.cards_merged, .skipped = skipped ? 1 : 0 },
			skipped ? "document-skipped" : "document-completed", skipped ? std::optional<std::string>("no-cards-produced") : std::nullopt);
		finished.source_ref = document.source_ref;
		deps_.logger.append(finished);
	} catch (...) {
		outcome.failed = true;
		isolate_document_failure(run, source, descriptor, std::current_exception());
	}
	run.follower.document_done(source, outcome);
}

void IngestService::isolate_document_failure(Run& run, const std::string& source, const readers::SourceDocumentDescriptor& descriptor, std::exception_ptr error) {
	const std::string& id = run.record.id;
	const ClassifiedIngestError classified = classify_ingest_error(std::move(error));
	run.fail_with({
		.source = source,
		.locator = descriptor.locator,
		.error_kind = classified.kind,
		.error_message = classified.message,
		.scope = std::string(FAILURE_SCOPE_DOCUMENT),
	});
	deps_.warning_sink("Ingest document failed (run " + id + "): " + source + ":" + descriptor.locator + " — " + classified.kind);
	//記録する側 (DB / jsonl) の失敗で run 全体を落とさない (それでは文書ごとの隔離にならない)。握りつぶさず警告に出し、
	//run は completed-with-errors として続ける (operations.md §4)
	try {
		deps_.failures.record({
			.source = source,
			.locator = descriptor.locator,
			.mtime_ms = descriptor.mtime_ms,
			.native_id = descriptor.native_id,
			.run_id = id,
			.error_kind = classified.kind,
			.error_message = classified.message,
		});
	} catch (...) {
		deps_.warning_sink("Failed to persist ingest failure for " + source + ":" + descriptor.locator + " ("
			+ log::exception_type_name(std::current_exception()) + "); --retry-failed will not pick it up");
	}
	try {
		IngestLogEntry entry = log_entry(id, source, {}, "document-failed", classified.message);
		entry.source_ref = source + ":" + descriptor.locator;
		entry.error_kind = classified.kind;
		deps_.logger.append(entry);
	} catch (...) {
		deps_.warning_sink("Failed to write ingest document failure log for run " + id + " ("
			+ log::exception_type_name(std::current_exception()) + ")");
	}
}

std::optional<IngestRunQuestions> IngestService::run_completion_hook(Run& run, std::string_view status) {
	//SPEC-GENIUS-ACTIVE-QUESTION-INGEST
	if (deps_.completion_hook == nullptr) return std::nullopt;
	try {
		return deps_.completion_hook->on_run_completed(status, &run.follower);
	} catch (...) {
		deps_.warning_sink("Ingest run " + run.record.id + " question generation failed: " + exception_message(std::current_exception()));
		return std::nullopt;
	}
}

std::optional<IngestElegantiaStats> IngestService::flush_elegantia(Run& run, const std::string& source) {
	//前の run までに失敗して outbox に残った行もここで再試行する。連携の失敗は ingest の失敗ではないので status は覆さない
	if (deps_.elegantia_route == nullptr) return std::nullopt;
	const std::string& id = run.record.id;
	run.follower.after_started(IngestAfterStep::elegantia);
	IngestElegantiaStats stats;
	try {
		stats = deps_.elegantia_route->flush();
	} catch (...) {
		const std::string detail = "Elegantia outbox flush failed (" + log::exception_type_name(std::current_exception()) + ")";
		run.follower.after_failed(IngestAfterStep::elegantia, AFTER_ELEGANTIA_UNREACHABLE);
		deps_.warning_sink("Ingest run " + id + ": " + detail);
		deps_.logger.append(log_entry(id, source, {}, "elegantia-failed", detail));
		return std::nullopt;
	}
	run.follower.after_done(IngestAfterStep::elegantia, { .a = stats.registered, .b = stats.failed });
	IngestLogEntry entry = log_entry(id, source, {}, "elegantia-flushed");
	entry.elegantia = stats;
	deps_.logger.append(entry);
	return stats;
}

void IngestService::notify_outcome(const std::string& run_id, std::string_view status, const std::vector<std::string>& sources,
	const std::vector<IngestRunNotificationFailure>& failures, const std::optional<std::string>& error,
	const std::optional<IngestRunQuestions>& questions) {
	//通知の失敗は握りつぶさず警告と logs/ingest.jsonl に出すが、ingest の結果は覆さない (§4)
	if (deps_.notifier == nullptr) return;
	try {
		deps_.notifier->notify_run_outcome({
			.run_id = run_id,
			.status = std::string(status),
			.sources = sources,
			.failed_documents = static_cast<std::int64_t>(failures.size()),
			.unresolved_failures = deps_.failures.count_unresolved(sources),
			.failures = failures,
			.error = error,
			.questions = questions,
		});
	} catch (...) {
		const std::string detail = exception_message(std::current_exception());
		deps_.warning_sink("Ingest run " + run_id + " Concordia notification failed: " + detail);
		try {
			deps_.logger.append(log_entry(run_id, sources.empty() ? std::string("memory") : sources.front(), {}, "notify-failed", detail));
		} catch (...) {
			deps_.warning_sink("Failed to write notify failure log for run " + run_id + " (" + log::exception_type_name(std::current_exception()) + ")");
		}
	}
}

IngestLogEntry IngestService::log_entry(const std::string& run_id, const std::string& source, const IngestTotals& totals, std::string_view event,
	std::optional<std::string> reason) const {
	return {
		.at = text::js_iso_string(deps_.clock()),
		.run_id = run_id,
		.source = source,
		.event = std::string(event),
		.reason = std::move(reason),
		.totals = totals,
		.source_ref = std::nullopt,
		.error_kind = std::nullopt,
		.elegantia = std::nullopt,
	};
}

}
