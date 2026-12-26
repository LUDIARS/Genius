// Domain: service-link
#include "wire/ingest_chains.hpp"

#include <algorithm>
#include <array>
#include <exception>
#include <string>
#include <utility>
#include <vector>

#include <portus/util.hpp>

#include "api/ingest_input.hpp"
#include "api/input_reader.hpp"
#include "ingest/ingest_options.hpp"
#include "wire/contract.hpp"
#include "wire/values.hpp"

namespace gn::wire {
namespace {

using ingest::IngestAfterStep;
using portus::ChainTree;
using portus::Json;
using portus::UnitEffect;

constexpr std::size_t MAX_BUNDLES = 24;	//ソース 1 つの、文書の束の数
constexpr std::size_t SOURCES_AT_ONCE = 2;
constexpr std::int64_t TIMEOUT_MS = 14'400'000;
constexpr std::int64_t WIND_DOWN_MS = 600'000;	//期限のこれだけ前に、新しい文書を始めるのをやめる

struct AfterUnit {
	IngestAfterStep step;
	const char* name;
	const char* a;	//IngestAfterCounts の a と b の、結果での名前
	const char* b;
};
constexpr std::array<AfterUnit, 4> AFTER_UNITS{ {
	{ IngestAfterStep::elegantia, "elegantia", "sent", "queued" },
	{ IngestAfterStep::housekeeping, "housekeeping", "pruned", "discarded" },
	{ IngestAfterStep::questions, "questions", "created", "sent" },
	{ IngestAfterStep::outcome_proposals, "outcome-proposals", "proposed", "asked" },
} };
constexpr std::size_t index_of(IngestAfterStep step) {
	for (std::size_t i = 0; i < AFTER_UNITS.size(); ++i) {
		if (AFTER_UNITS[i].step == step) return i;
	}
	return 0;
}

struct Counts {
	std::int64_t documents = 0;
	std::int64_t cards = 0;
	std::int64_t merged = 0;
	std::int64_t skipped = 0;
	std::int64_t failed = 0;

	void add(const ingest::IngestDocumentOutcome& outcome) {
		++documents;
		cards += outcome.cards_created;
		merged += outcome.cards_merged;
		if (outcome.failed) ++failed;
		else if (outcome.cards_created == 0) ++skipped;
	}
	Json json() const {
		return Json::object({ { "documents", documents }, { "cards", cards }, { "merged", merged }, { "skipped", skipped }, { "failed", failed } });
	}
};

std::string add_unit(ChainTree& tree, std::string_view parent, std::string name, std::string key, std::string after, bool required, std::int64_t now) {
	portus::UnitSpec spec;
	spec.name = std::move(name);
	spec.key = std::move(key);
	spec.after = std::move(after);
	spec.required = required;
	return tree.add(parent, spec, now).unit;
}

}

//取り込み 1 回と、木の中の場所。IngestRunFollower の関数は run の糸から来る
//  source ごとの項目は、その source の呼び出しが順に来るので守らなくてよい。数の合計は advance の中 (木の錠の下) だけで触る
class IngestChains::Job final : public ingest::IngestRunFollower {
public:
	Job(IngestChains& chains, portus::ChainKey key, const std::vector<std::string>& sources, std::int64_t deadline_ms)
		: chains_(chains), advance_(chains.advance_), key_(std::move(key)), wind_down_at_ms_(deadline_ms - std::min(WIND_DOWN_MS, (deadline_ms - portus::now_ms()) / 2)) {
		for (const std::string& source : sources) sources_.emplace(source, Source{});
		unlisted_ = sources.size();
		last_source_ = sources.back();
		order_ = sources;
	}

	void open() {
		advance([this](ChainTree& tree, std::int64_t now) {
			(void)tree.start(tree.call(), now);
			for (const std::string& name : order_) sources_.at(name).unit = add_unit(tree, tree.call(), "source", name, {}, false, now);
			for (std::size_t i = 0; i < AFTER_UNITS.size(); ++i) {
				after_[i] = add_unit(tree, tree.call(), AFTER_UNITS[i].name, {}, sources_.at(last_source_).unit, false, now);
			}
			publish(tree, now);
		});
	}
	//取り込みを始められなかった
	void refuse(const char* kind) {
		advance([&](ChainTree& tree, std::int64_t now) { (void)tree.fail(tree.call(), { kind, true, std::nullopt }, UnitEffect::none, now); });
	}
	void cancel() { cancelled_ = true; }

	ingest::IngestStop stop() override {
		if (cancelled_) return ingest::IngestStop::cancelled;
		return chains_.stopping_ || portus::now_ms() >= wind_down_at_ms_ ? ingest::IngestStop::wind_down : ingest::IngestStop::none;
	}

	void run_started(const ingest::IngestRunRecord& run) override {
		advance([&](ChainTree& tree, std::int64_t now) {
			run_id_ = run.id;
			publish(tree, now);
		});
	}

	void source_started(const std::string& name) override {
		Source& source = sources_.at(name);
		advance([&](ChainTree& tree, std::int64_t now) {
			(void)tree.start(source.unit, now);
			source.child = add_unit(tree, source.unit, "list", {}, {}, true, now);
			(void)tree.start(source.child, now);
		});
	}

	void documents_listed(const std::string& name, std::int64_t documents) override {
		Source& source = sources_.at(name);
		advance([&](ChainTree& tree, std::int64_t now) {
			//単位の数の上限を、まだ数えていない source と分け合う (最後の束の後の cursor の分を残す)
			const std::size_t share = tree.units_left() / std::max<std::size_t>(unlisted_--, 1);
			const auto bundles = static_cast<std::int64_t>(std::clamp<std::size_t>(share, 3, MAX_BUNDLES + 2) - 2);
			source.bundle_size = (documents + bundles - 1) / bundles;
			source.left = documents;
			source.list = source.child;
			(void)tree.set_result(source.child, Json::object({ { "documents", documents } }));
			(void)tree.finish(source.child, now, UnitEffect::none);
			if (documents > 0) open_bundle(source, tree, now);
		});
	}

	void document_done(const std::string& name, const ingest::IngestDocumentOutcome& outcome) override {
		Source& source = sources_.at(name);
		advance([&](ChainTree& tree, std::int64_t now) {
			total_.add(outcome);
			source.total.add(outcome);
			source.bundle.add(outcome);
			--source.left;
			if (source.bundle.documents == source.bundle_size || source.left == 0) {
				close_bundle(source, tree, now);
				if (source.left > 0 && stop() == ingest::IngestStop::none) open_bundle(source, tree, now);
			}
			publish(tree, now);
		});
	}

	void documents_done(const std::string& name) override {
		Source& source = sources_.at(name);
		advance([&](ChainTree& tree, std::int64_t now) {
			const std::string after = source.bundles > 0 ? source.last_bundle : source.list;
			close_bundle(source, tree, now);
			source.child = add_unit(tree, source.unit, "cursor", {}, after, true, now);
			(void)tree.start(source.child, now);
		});
	}

	void cursor_saved(const std::string& name, bool advanced) override {
		Source& source = sources_.at(name);
		advance([&](ChainTree& tree, std::int64_t now) {
			(void)tree.set_result(source.child, Json::object({ { "advanced", advanced } }));
			(void)tree.finish(source.child, now, advanced ? UnitEffect::committed : UnitEffect::none);
			source.child.clear();
		});
	}

	void source_done(const std::string& name, std::int64_t remaining) override {
		Source& source = sources_.at(name);
		advance([&](ChainTree& tree, std::int64_t now) {
			close_bundle(source, tree, now);
			remaining_ += remaining;
			Json result = source.total.json();
			result.set("remaining", remaining);
			(void)tree.set_result(source.unit, std::move(result));
			(void)tree.finish(source.unit, now, UnitEffect::none);
			source.ended = true;
			publish(tree, now);
		});
	}

	void source_failed(const std::string& name, std::string_view kind) override {
		Source& source = sources_.at(name);
		advance([&](ChainTree& tree, std::int64_t now) {
			if (kind == ingest::SOURCE_MISSING) ++missing_;
			else source_failures_.push_back(Json::object({ { "source", name }, { "kind", std::string(kind) } }));
			end_source(source, tree, kind, now);
			publish(tree, now);
		});
	}

	void after_started(IngestAfterStep step) override {
		advance([&](ChainTree& tree, std::int64_t now) { (void)tree.start(after_[index_of(step)], now); });
	}
	void after_done(IngestAfterStep step, const ingest::IngestAfterCounts& counts) override {
		advance([&](ChainTree& tree, std::int64_t now) { finish_after(tree, index_of(step), counts, now); });
	}
	void after_failed(IngestAfterStep step, std::string_view kind) override {
		advance([&](ChainTree& tree, std::int64_t now) {
			const std::size_t at = index_of(step);
			(void)tree.fail(after_[at], { std::string(kind), true, std::nullopt }, UnitEffect::unknown, now);
			after_[at].clear();
		});
	}

	void run_ended(const std::optional<std::string>& error, const std::optional<std::int64_t>& unresolved_failures) override {
		advance([&](ChainTree& tree, std::int64_t now) {
			unresolved_ = unresolved_failures;
			publish(tree, now);
			if (stop() == ingest::IngestStop::cancelled) return end_cancelled(tree, now);
			for (const std::string& name : order_) {
				if (Source& source = sources_.at(name); !source.ended) end_source(source, tree, ingest::SOURCE_STORE_FAILED, now);
			}
			if (error) {
				(void)tree.fail(tree.call(), { std::string(ingest::SOURCE_STORE_FAILED), true, std::nullopt }, UnitEffect::unknown, now);
				return;
			}
			//設定で無効な後の処理は、することが無かった
			for (std::size_t i = 0; i < AFTER_UNITS.size(); ++i) {
				if (after_[i].empty()) continue;
				(void)tree.start(after_[i], now);
				finish_after(tree, i, {}, now);
			}
			if (!source_failures_.empty() && source_failures_.size() + missing_ == order_.size()) {
				(void)tree.fail(tree.call(), { "all-sources-failed", true, std::nullopt }, UnitEffect::none, now);
				return;
			}
			(void)tree.finish(tree.call(), now, UnitEffect::none);
		});
		chains_.release(key_);
	}

private:
	struct Source {
		std::string unit;
		std::string list;	//数え終えるまで空
		std::string child;	//動いている子。無ければ空
		std::string last_bundle;
		std::int64_t bundle_size = 1;
		std::int64_t left = 0;	//まだ読んでいない文書
		int bundles = 0;
		Counts bundle;
		Counts total;
		bool ended = false;
	};

	void advance(const std::function<void(ChainTree& tree, std::int64_t now)>& act) { (void)advance_(key_, act); }

	//今までの件数。pending の間も読める
	void publish(ChainTree& tree, std::int64_t now) {
		Json data = total_.json();
		data.set("remaining", remaining_);
		data.set("sourceFailures", Json(source_failures_));
		if (unresolved_) data.set("unresolvedFailures", *unresolved_);
		if (!run_id_.empty()) data.set("runId", run_id_);
		(void)tree.set_data(std::move(data), now);
	}

	static void open_bundle(Source& source, ChainTree& tree, std::int64_t now) {
		source.bundle = {};
		++source.bundles;
		const std::string& after = source.bundles == 1 ? source.list : source.last_bundle;
		source.child = add_unit(tree, source.unit, "documents", std::to_string(source.bundles), after, true, now);
		source.last_bundle = source.child;
		(void)tree.start(source.child, now);
	}
	static void close_bundle(Source& source, ChainTree& tree, std::int64_t now) {
		if (source.child.empty() || source.child != source.last_bundle) return;
		(void)tree.set_result(source.child, source.bundle.json());
		(void)tree.finish(source.child, now, source.bundle.documents > 0 ? UnitEffect::committed : UnitEffect::none);
		source.child.clear();
	}
	static void end_source(Source& source, ChainTree& tree, std::string_view kind, std::int64_t now) {
		const portus::ChainProblem problem{ std::string(kind), kind != ingest::SOURCE_MISSING, std::nullopt };
		if (!source.child.empty()) (void)tree.fail(source.child, problem, source.list.empty() ? UnitEffect::none : UnitEffect::unknown, now);
		(void)tree.fail(source.unit, problem, UnitEffect::none, now);
		source.child.clear();
		source.ended = true;
	}
	void finish_after(ChainTree& tree, std::size_t at, const ingest::IngestAfterCounts& counts, std::int64_t now) {
		(void)tree.set_result(after_[at], Json::object({ { AFTER_UNITS[at].a, counts.a }, { AFTER_UNITS[at].b, counts.b } }));
		(void)tree.finish(after_[at], now, counts.a + counts.b > 0 ? UnitEffect::committed : UnitEffect::none);
		after_[at].clear();
	}
	void end_cancelled(ChainTree& tree, std::int64_t now) {
		for (auto& [name, source] : sources_) {
			if (!source.child.empty()) (void)tree.confirm_cancelled(source.child, source.bundle.documents > 0 ? UnitEffect::committed : UnitEffect::none, now);
			if (!source.ended) (void)tree.confirm_cancelled(source.unit, UnitEffect::none, now);
		}
		(void)tree.confirm_cancelled(tree.call(), UnitEffect::none, now);
	}

	IngestChains& chains_;
	const celeritas::ChainService::Advance advance_;
	const portus::ChainKey key_;
	const std::int64_t wind_down_at_ms_;
	std::atomic<bool> cancelled_{ false };
	std::vector<std::string> order_;
	std::string last_source_;
	std::map<std::string, Source> sources_;	//組んだ後は、項目を足さない
	std::array<std::string, AFTER_UNITS.size()> after_;	//終わったら空
	std::size_t unlisted_ = 0;
	Counts total_;
	std::int64_t remaining_ = 0;
	std::size_t missing_ = 0;
	Json::Array source_failures_;
	std::optional<std::int64_t> unresolved_;
	std::string run_id_;
};

portus::ChainOperation IngestChains::declaration() {
	portus::ChainOperation out;
	out.operation = static_cast<std::uint16_t>(OperationNumber::ingest_run);
	out.contract_version = CONTRACT_VERSION;
	out.root_name = "ingest-run";
	out.wait_ms = 1'000;
	out.timeout_ms = TIMEOUT_MS;
	out.retain_ms = 86'400'000;
	out.durable = true;
	out.cancellable = true;
	out.required_units = 1 + 7 + AFTER_UNITS.size() + 7 * 3;	//ソース 7 つに、一覧と束 1 つとカーソル
	out.required_depth = 3;
	return out;
}

celeritas::ChainEntrance IngestChains::entrance() {
	celeritas::ChainEntrance out;
	out.declaration = declaration();
	out.errors = contract_errors();
	out.check = [this](const celeritas::Request& request) { return check(request); };
	out.begin = [this](const portus::ChainKey& key, const celeritas::Request& request) { begin(key, request); };
	return out;
}

std::optional<celeritas::Refusal> IngestChains::check(const celeritas::Request& request) {
	try {
		require_caller(request, { "concordia" });
		const ingest::IngestOptions options = api::read_ingest_options(chain_input(request));
		if (is_known_chain(request, advance_)) return std::nullopt;
		if (stopping_) throw Refused(ErrorCode::busy, true, "the server is stopping");
		sources_.check(options);
		return std::nullopt;
	} catch (const Refused& refused) {
		return to_refusal(refused);
	} catch (const ingest::IngestSourceMissingError& error) {
		return to_refusal(Refused(ErrorCode::source_not_configured, false, error.what()));
	} catch (const ingest::IngestSourceBusyError& error) {
		return to_refusal(Refused(ErrorCode::ingest_busy, true, error.what()));
	} catch (const ingest::IngestValidationError& error) {
		return to_refusal(Refused(ErrorCode::invalid_argument, false, error.what()));
	} catch (const api::ApiInputError& error) {
		return to_refusal(Refused(ErrorCode::invalid_argument, false, error.what()));
	}
}

void IngestChains::begin(const portus::ChainKey& key, const celeritas::Request& request) {
	const ingest::IngestOptions options = api::read_ingest_options(chain_input(request));
	const std::int64_t latest = portus::now_ms() + TIMEOUT_MS;
	const auto job = std::make_shared<Job>(*this, key, ingest::normalize_ingest_options(options).sources,
		std::min(latest, chain_context(request).deadline_ms.value_or(latest)));
	{
		const std::lock_guard lock(mutex_);
		jobs_[key] = job;
	}
	job->open();
	const char* refused = nullptr;
	try {
		(void)sources_.start(options, { .follower = job, .sources_at_once = SOURCES_AT_ONCE });
		return;
	} catch (const ingest::IngestSourceBusyError&) {
		refused = "ingest-busy";	//同時に来た二つの要求が、どちらも check を通った
	} catch (const std::exception& error) {
		log_("[service-link] an ingest run cannot start: " + std::string(error.what()));
		refused = "store-failed";
	}
	job->refuse(refused);
	release(key);
}

void IngestChains::cancel(const portus::ChainKey& key) {
	const std::lock_guard lock(mutex_);
	if (const auto found = jobs_.find(key); found != jobs_.end()) found->second->cancel();
}

void IngestChains::release(const portus::ChainKey& key) {
	//錠を持ったまま知らせる: 待っている stop が戻ると、この部品は壊される
	const std::lock_guard lock(mutex_);
	jobs_.erase(key);
	idle_.notify_all();
}

void IngestChains::stop() {
	stopping_ = true;
	std::unique_lock lock(mutex_);
	idle_.wait(lock, [this] { return jobs_.empty(); });
}

}
