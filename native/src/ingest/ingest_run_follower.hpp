// Domain: ingest-pipeline
#pragma once
//run の進みを受け取り、途中で止める口。サービス間の接続 (wire/ingest_chain) が、作業の単位の木に写す
//  渡さない run (HTTP の口) は今までどおり、最後まで止まらずに動く。
//  1 つの source の呼び出しは順に来るが、違う source の呼び出しは別の糸から同時に来る。どれも投げない
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace gn::ingest {

struct IngestRunRecord;

enum class IngestStop {
	none,
	wind_down,	//新しい文書を始めない。読み終えた所まで cursor を進め、残りの数を返して、後の処理をして終える
	cancelled,	//新しい文書を始めない。cursor を進めず、後の処理もしない
};

//文書 1 件の結果
struct IngestDocumentOutcome {
	std::int64_t cards_created = 0;
	std::int64_t cards_merged = 0;
	bool failed = false;	//ingest_failures に隔離した
};

//source ごとの失敗の種類 (error.kind にそのまま使う)
inline constexpr std::string_view SOURCE_MISSING = "source-missing";	//設定が無く、allow_missing で飛ばした。run の失敗には数えない
inline constexpr std::string_view SOURCE_UNREACHABLE = "source-unreachable";
inline constexpr std::string_view SOURCE_TIMEOUT = "source-timeout";
inline constexpr std::string_view SOURCE_STORE_FAILED = "store-failed";	//カーソルなどの保存先が使えない

//後の処理の失敗の種類
inline constexpr std::string_view AFTER_ELEGANTIA_UNREACHABLE = "elegantia-unreachable";
inline constexpr std::string_view AFTER_GENERATION_UNAVAILABLE = "generation-unavailable";
inline constexpr std::string_view AFTER_NOTICE_FAILED = "notice-failed";
inline constexpr std::string_view AFTER_STORE_FAILED = "store-failed";

//run の後の処理
enum class IngestAfterStep { elegantia, housekeeping, questions, outcome_proposals };

//後の処理の件数。a と b の名前は step で決まる (elegantia: 送った・残った、housekeeping: 消した・外した、questions: 作った・出した、
//outcome_proposals: 案にした・聞いた)
struct IngestAfterCounts {
	std::int64_t a = 0;
	std::int64_t b = 0;
};

class IngestRunFollower {
public:
	virtual ~IngestRunFollower() = default;

	//文書と文書の間、source の前、後の処理の前に呼ぶ
	virtual IngestStop stop() = 0;

	virtual void run_started(const IngestRunRecord& run) = 0;
	virtual void source_started(const std::string& source) = 0;
	//これから読む文書の数
	virtual void documents_listed(const std::string& source, std::int64_t documents) = 0;
	virtual void document_done(const std::string& source, const IngestDocumentOutcome& outcome) = 0;
	//文書はここまで。次は cursor_saved か source_failed (retry_failed の run では、すぐ source_done)
	virtual void documents_done(const std::string& source) = 0;
	virtual void cursor_saved(const std::string& source, bool advanced) = 0;
	//remaining = 数えたのに読まなかった文書
	virtual void source_done(const std::string& source, std::int64_t remaining) = 0;
	virtual void source_failed(const std::string& source, std::string_view kind) = 0;

	virtual void after_started(IngestAfterStep step) = 0;
	virtual void after_done(IngestAfterStep step, const IngestAfterCounts& counts) = 0;
	virtual void after_failed(IngestAfterStep step, std::string_view kind) = 0;

	//記録を閉じた後に 1 度だけ。run の全体が落ちたか、cancelled で止めたなら error がある。unresolved は、数えられなければ空
	virtual void run_ended(const std::optional<std::string>& error, const std::optional<std::int64_t>& unresolved_failures) = 0;
};

//だれも見ていない run
class IgnoredIngestRun : public IngestRunFollower {
public:
	IngestStop stop() override { return IngestStop::none; }
	void run_started(const IngestRunRecord&) override {}
	void source_started(const std::string&) override {}
	void documents_listed(const std::string&, std::int64_t) override {}
	void document_done(const std::string&, const IngestDocumentOutcome&) override {}
	void documents_done(const std::string&) override {}
	void cursor_saved(const std::string&, bool) override {}
	void source_done(const std::string&, std::int64_t) override {}
	void source_failed(const std::string&, std::string_view) override {}
	void after_started(IngestAfterStep) override {}
	void after_done(IngestAfterStep, const IngestAfterCounts&) override {}
	void after_failed(IngestAfterStep, std::string_view) override {}
	void run_ended(const std::optional<std::string>&, const std::optional<std::int64_t>&) override {}
};

struct IngestFollow {
	std::shared_ptr<IngestRunFollower> follower{};	//空なら、進みをだれにも伝えず、終わりを Concordia へ知らせる
	std::size_t sources_at_once = 1;
};

}
