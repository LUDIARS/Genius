// Domain: elegantia-route
//@implements SPEC-GENIUS-ELEGANTIA-ROUTE
#include "elegantia/quality_router.hpp"

#include <stdexcept>
#include <utility>

#include "elegantia/antipattern_payload.hpp"
#include "elegantia/quality_route_eligibility.hpp"
#include "log/exception_type_name.hpp"

namespace gn::elegantia {
namespace {

constexpr const char* INSTRUCTIONS =
	"Decide whether this judgment card states a generalizable product quality standard or "
	"implementation anti-pattern: a UX quality bar, a responsiveness/latency rule, or a bad "
	"practice that code review should flag in any product. A one-off personal decision tied to "
	"a specific situation, schedule, person, project status or workflow preference is not one.";

constexpr const char* CRITERIA_TRUE = "the card is a reusable quality standard or anti-pattern that applies across products";
constexpr const char* CRITERIA_FALSE = "the card is an individual situational judgment, preference or project-specific decision";

//判定の対象は public だけだが、外へ出してよいかは visibility から申し出る (categorize と同じ)
classify::Disclosure disclosure_of(const domain::CloneCard& card) {
	return card.visibility == "public" ? classify::Disclosure::public_ : classify::Disclosure::local_only;
}

//TS 版の error.name に合わせて名前空間を落とす (gn::elegantia::ElegantiaRequestError → ElegantiaRequestError)。
//std 以外の例外は "UnknownError"
std::string error_name(const std::exception_ptr& error) {
	try {
		std::rethrow_exception(error);
	} catch (const std::exception&) {
		const std::string name = log::exception_type_name(error);
		if (name.find('<') != std::string::npos) return name;
		const std::size_t separator = name.rfind("::");
		return separator == std::string::npos ? name : name.substr(separator + 2);
	} catch (...) {
		return "UnknownError";
	}
}

//警告に載せてよい詳細。HTTP status しか含まない ElegantiaRequestError だけ (カード本文・判定の backend の応答は載せない)
std::string safe_detail(const std::exception_ptr& error) {
	try {
		std::rethrow_exception(error);
	} catch (const ElegantiaRequestError& request_error) {
		return std::string(": ") + request_error.what();
	} catch (...) {
		return "";
	}
}

}

ElegantiaQualityRouter::ElegantiaQualityRouter(ElegantiaQualityRouterOptions options) : options_(std::move(options)) {
	if (!options_.card_by_id || !options_.sink) throw std::invalid_argument("ElegantiaQualityRouter needs card_by_id and a sink");
	if (!options_.warning_sink) options_.warning_sink = log::stderr_warning_sink();
}

void ElegantiaQualityRouter::on_card_saved(const domain::CloneCard& card) {
	if (!quality_route_eligible(card)) return;
	options_.outbox.enqueue(card.id);
}

ingest::IngestElegantiaStats ElegantiaQualityRouter::flush() {
	const std::lock_guard lock(flush_mutex_);
	ingest::IngestElegantiaStats stats;
	for (const ElegantiaOutboxRow& row : options_.outbox.list_pending(options_.max_per_run)) {
		const std::optional<domain::CloneCard> card = options_.card_by_id(row.card_id);
		//積んだ後に sensitive へ編集・置き換え・退役されたカードは送らない
		if (!card.has_value() || !quality_route_eligible(*card)) {
			options_.outbox.mark_skipped(row.card_id);
			continue;
		}
		const Outcome outcome = process(row, *card);
		if (outcome == Outcome::registered) stats.registered += 1;
		if (outcome == Outcome::failed) stats.failed += 1;
	}
	return stats;
}

ElegantiaQualityRouter::Outcome ElegantiaQualityRouter::process(const ElegantiaOutboxRow& row, const domain::CloneCard& card) {
	if (row.state == "pending-classify") {
		bool yes = false;
		try {
			classify::NoulRequest request;
			request.purpose = classify::ClassifyPurpose::quality_route;
			request.instructions = INSTRUCTIONS;
			request.criteria = classify::NoulCriteria{ .true_means = CRITERIA_TRUE, .false_means = CRITERIA_FALSE };
			request.threshold = options_.threshold;
			json::Value evidence = json::Value::object();
			evidence.set("situation", card.situation);
			evidence.set("judgment", card.judgment);
			evidence.set("rationale", card.rationale);
			request.evidence = std::move(evidence);
			request.disclosure = disclosure_of(card);
			const classify::NoulJudgment judgment = options_.classifier.noul(request);
			yes = judgment.probability >= options_.threshold;
			options_.outbox.mark_classified(card.id, yes, judgment.probability);
		} catch (...) {
			return fail(card.id, ElegantiaOutboxStage::classify, std::current_exception());
		}
		if (!yes) return Outcome::rejected;
	}
	try {
		const ElegantiaRegistration registration = options_.sink->register_antipattern(to_elegantia_antipattern(card));
		options_.outbox.mark_sent(card.id, registration.id);
		return Outcome::registered;
	} catch (...) {
		return fail(card.id, ElegantiaOutboxStage::send, std::current_exception());
	}
}

ElegantiaQualityRouter::Outcome ElegantiaQualityRouter::fail(const std::string& card_id, ElegantiaOutboxStage stage, const std::exception_ptr& error) {
	const std::string name = error_name(error);
	options_.outbox.record_failure(card_id, stage, name);
	options_.warning_sink("[elegantia] " + std::string(outbox_stage_name(stage)) + " failed for card " + card_id + " (" + name + safe_detail(error) +
		"); will retry");
	return Outcome::failed;
}

}
