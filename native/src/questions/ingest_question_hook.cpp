// Domain: active-questioning
#include "questions/ingest_question_hook.hpp"

#include <exception>
#include <stdexcept>
#include <utility>

namespace gn::questions {
namespace {

std::string current_message() {
	try {
		throw;
	} catch (const std::exception& error) {
		return error.what();
	} catch (...) {
		return "unknown";
	}
}

}

IngestQuestionHook::IngestQuestionHook(IngestQuestionHookOptions options) : options_(std::move(options)) {
	if (!options_.generate) throw std::invalid_argument("ingest question hook requires generate");
	if (!options_.warning_sink) options_.warning_sink = log::stderr_warning_sink();
}

ingest::IngestRunQuestions IngestQuestionHook::on_run_completed(std::string_view, ingest::IngestRunFollower* follower) {
	ingest::IgnoredIngestRun nobody;
	ingest::IngestRunFollower& told = follower != nullptr ? *follower : nobody;
	housekeeping(told);
	if (told.stop() == ingest::IngestStop::cancelled) return {};
	QuestionGenerationResult result;
	try {
		result = questions(told);
	} catch (...) {
		outcomes(told);
		throw;
	}
	outcomes(told);
	return { .created = static_cast<std::int64_t>(result.created.size()), .open_count = result.open_count };
}

void IngestQuestionHook::housekeeping(ingest::IngestRunFollower& follower) {
	constexpr auto STEP = ingest::IngestAfterStep::housekeeping;
	follower.after_started(STEP);
	const std::optional<std::int64_t> pruned = prune_query_log();
	const std::optional<std::int64_t> discarded = sweep_ended_sessions();
	if (pruned && discarded) follower.after_done(STEP, { .a = *pruned, .b = *discarded });
	else follower.after_failed(STEP, ingest::AFTER_STORE_FAILED);
}

QuestionGenerationResult IngestQuestionHook::questions(ingest::IngestRunFollower& follower) {
	constexpr auto STEP = ingest::IngestAfterStep::questions;
	follower.after_started(STEP);
	QuestionGenerationResult result;
	try {
		result = options_.generate();
	} catch (...) {
		(void)relay_to_discord();
		follower.after_failed(STEP, ingest::AFTER_GENERATION_UNAVAILABLE);
		throw;
	}
	if (const auto relayed = relay_to_discord()) follower.after_done(STEP, { .a = static_cast<std::int64_t>(result.created.size()), .b = relayed->asked });
	else follower.after_failed(STEP, ingest::AFTER_NOTICE_FAILED);
	return result;
}

void IngestQuestionHook::outcomes(ingest::IngestRunFollower& follower) {
	constexpr auto STEP = ingest::IngestAfterStep::outcome_proposals;
	if (follower.stop() == ingest::IngestStop::cancelled) return;
	follower.after_started(STEP);
	const auto proposals = run_outcome_proposals();
	const auto followups = run_outcome_followups();
	if (!proposals) follower.after_failed(STEP, ingest::AFTER_GENERATION_UNAVAILABLE);
	else if (!followups) follower.after_failed(STEP, ingest::AFTER_NOTICE_FAILED);
	else follower.after_done(STEP, { .a = proposals->proposed, .b = followups->asked });
}

std::optional<OutcomeProposalCounts> IngestQuestionHook::run_outcome_proposals() {
	//案ができなくても「結果は?」の配信はいつもどおり出す (outcome-lifelog.md §8)
	if (!options_.outcome_proposals) return OutcomeProposalCounts{};
	try {
		const auto counts = options_.outcome_proposals();
		if (counts.proposed > 0 || counts.unknown > 0 || counts.failed > 0) {
			options_.warning_sink("[outcome] proposals: proposed " + std::to_string(counts.proposed) + ", unknown " + std::to_string(counts.unknown) + ", failed "
				+ std::to_string(counts.failed));
		}
		return counts;
	} catch (...) {
		options_.warning_sink("[outcome] proposal run failed: " + current_message());
		return std::nullopt;
	}
}

std::optional<OutcomeFollowupCounts> IngestQuestionHook::run_outcome_followups() {
	//SPEC-GENIUS-OUTCOME-FOLLOWUP。補完の質問の relay とは別に失敗させる (片方の障害でもう片方を止めない)
	if (!options_.outcome_followups) return OutcomeFollowupCounts{};
	try {
		const auto counts = options_.outcome_followups();
		if (counts.asked > 0 || counts.recorded > 0) {
			options_.warning_sink("[outcome] follow-ups: asked " + std::to_string(counts.asked) + ", recorded " + std::to_string(counts.recorded));
		}
		return counts;
	} catch (...) {
		options_.warning_sink("[outcome] follow-up relay failed: " + current_message());
		return std::nullopt;
	}
}

std::optional<RelayRunCounts> IngestQuestionHook::relay_to_discord() {
	//ここが失敗しても質問は WebUI に残るので、生成の結果は返す (片方の経路の障害で両方を止めない、§3.2)
	if (!options_.relay) return RelayRunCounts{};
	try {
		const auto counts = options_.relay();
		if (counts.asked > 0 || counts.answered > 0) {
			options_.warning_sink("[questions] Discord: asked " + std::to_string(counts.asked) + ", answered " + std::to_string(counts.answered));
		}
		return counts;
	} catch (...) {
		options_.warning_sink("[questions] Discord relay failed: " + current_message());
		return std::nullopt;
	}
}

std::optional<std::int64_t> IngestQuestionHook::sweep_ended_sessions() {
	//生成より先に回し、終わったセッションの質問が占めていた枠を今回の生成に使えるようにする。失敗しても生成は止めない
	if (!options_.sweep_ended_sessions) return 0;
	try {
		return options_.sweep_ended_sessions().discarded;
	} catch (...) {
		options_.warning_sink("[questions] ended-session sweep failed: " + current_message());
		return std::nullopt;
	}
}

std::optional<std::int64_t> IngestQuestionHook::prune_query_log() {
	//起動のときだけの削除では、ingest が止まっている間に保持期間が際限なく伸びる (§1.2)。失敗は生成を巻き込まない
	if (!options_.prune_query_log || !options_.retention_days) return 0;
	try {
		const std::int64_t deleted = options_.prune_query_log(*options_.retention_days);
		if (deleted > 0) {
			options_.warning_sink("[query-log] deleted " + std::to_string(deleted) + " entries past " + std::to_string(*options_.retention_days) + " days");
		}
		return deleted;
	} catch (...) {
		options_.warning_sink("[query-log] retention delete failed after ingest: " + current_message());
		return std::nullopt;
	}
}

}
