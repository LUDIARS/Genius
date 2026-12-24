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

ingest::IngestRunQuestions IngestQuestionHook::on_run_completed(std::string_view) {
	prune_query_log();
	sweep_ended_sessions();
	QuestionGenerationResult result;
	try {
		result = options_.generate();
	} catch (...) {
		relay_to_discord();
		run_outcome_proposals();
		run_outcome_followups();
		throw;
	}
	relay_to_discord();
	run_outcome_proposals();
	run_outcome_followups();
	return { .created = static_cast<std::int64_t>(result.created.size()), .open_count = result.open_count };
}

void IngestQuestionHook::run_outcome_proposals() {
	//案ができなくても「結果は?」の配信はいつもどおり出す (outcome-lifelog.md §8)
	if (!options_.outcome_proposals) return;
	try {
		const auto counts = options_.outcome_proposals();
		if (counts.proposed > 0 || counts.unknown > 0 || counts.failed > 0) {
			options_.warning_sink("[outcome] proposals: proposed " + std::to_string(counts.proposed) + ", unknown " + std::to_string(counts.unknown) + ", failed "
				+ std::to_string(counts.failed));
		}
	} catch (...) {
		options_.warning_sink("[outcome] proposal run failed: " + current_message());
	}
}

void IngestQuestionHook::run_outcome_followups() {
	//SPEC-GENIUS-OUTCOME-FOLLOWUP。補完の質問の relay とは別に失敗させる (片方の障害でもう片方を止めない)
	if (!options_.outcome_followups) return;
	try {
		const auto counts = options_.outcome_followups();
		if (counts.asked > 0 || counts.recorded > 0) {
			options_.warning_sink("[outcome] follow-ups: asked " + std::to_string(counts.asked) + ", recorded " + std::to_string(counts.recorded));
		}
	} catch (...) {
		options_.warning_sink("[outcome] follow-up relay failed: " + current_message());
	}
}

void IngestQuestionHook::relay_to_discord() {
	//ここが失敗しても質問は WebUI に残るので、生成の結果は返す (片方の経路の障害で両方を止めない、§3.2)
	if (!options_.relay) return;
	try {
		const auto counts = options_.relay();
		if (counts.asked > 0 || counts.answered > 0) {
			options_.warning_sink("[questions] Discord: asked " + std::to_string(counts.asked) + ", answered " + std::to_string(counts.answered));
		}
	} catch (...) {
		options_.warning_sink("[questions] Discord relay failed: " + current_message());
	}
}

void IngestQuestionHook::sweep_ended_sessions() {
	//生成より先に回し、終わったセッションの質問が占めていた枠を今回の生成に使えるようにする。失敗しても生成は止めない
	if (!options_.sweep_ended_sessions) return;
	try {
		(void)options_.sweep_ended_sessions();
	} catch (...) {
		options_.warning_sink("[questions] ended-session sweep failed: " + current_message());
	}
}

void IngestQuestionHook::prune_query_log() {
	//起動のときだけの削除では、ingest が止まっている間に保持期間が際限なく伸びる (§1.2)。失敗は生成を巻き込まない
	if (!options_.prune_query_log || !options_.retention_days) return;
	try {
		const std::int64_t deleted = options_.prune_query_log(*options_.retention_days);
		if (deleted > 0) {
			options_.warning_sink("[query-log] deleted " + std::to_string(deleted) + " entries past " + std::to_string(*options_.retention_days) + " days");
		}
	} catch (...) {
		options_.warning_sink("[query-log] retention delete failed after ingest: " + current_message());
	}
}

}
