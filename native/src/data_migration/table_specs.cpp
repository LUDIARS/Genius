// Domain: data-migration
#include "data_migration/table_specs.hpp"

namespace gn::data_migration {
namespace {

using enum ColumnKind;

constexpr ColumnSpec CATEGORIES[]{ { "name" }, { "description" }, { "created_at", integer } };
constexpr ColumnSpec CARDS[]{
	{ "id" }, { "domain" }, { "visibility" }, { "situation" }, { "judgment" }, { "rationale" }, { "tags" }, { "source_ref" },
	{ "source_tier", integer }, { "confidence", real }, { "superseded_by" }, { "created_at", integer }, { "updated_at", integer },
	{ "category" }, { "retired_at", integer }, { "retired_reason" }, { "feedback_reset_at", integer }, { "decided_by" },
	{ "discarded_at", integer }, { "discard_reason" },
};
constexpr ColumnSpec REVISIONS[]{ { "id" }, { "card_id" }, { "changed_fields" }, { "changed_by" }, { "changed_at", integer } };
constexpr ColumnSpec VECTORS[]{ { "card_id" }, { "embedding", vector } };
constexpr ColumnSpec EMBEDDING_META[]{ { "model" }, { "dim", integer }, { "is_active", integer } };
constexpr ColumnSpec EMBEDDING_CACHE[]{
	{ "model" }, { "dim", integer }, { "format_version", integer }, { "text_sha256" }, { "embedding", blob }, { "created_at", integer },
};
constexpr ColumnSpec INGEST_STATE[]{ { "source" }, { "cursor" }, { "updated_at", integer } };
constexpr ColumnSpec RUNS[]{
	{ "id" }, { "source" }, { "files_processed", integer }, { "cards_created", integer }, { "cards_merged", integer },
	{ "skipped", integer }, { "started_at", integer }, { "finished_at", integer }, { "notes" },
};
constexpr ColumnSpec INGEST_FAILURES[]{
	{ "source" }, { "locator" }, { "mtime_ms", real }, { "native_id" }, { "run_id" }, { "error_kind" }, { "error_message" },
	{ "failed_at", integer }, { "resolved_at", integer },
};
constexpr ColumnSpec QUESTIONS[]{
	{ "id" }, { "question" }, { "context" }, { "category" }, { "domain" }, { "visibility" }, { "gap_kind" }, { "status" },
	{ "asked_at", integer }, { "answered_at", integer }, { "discord_message_id" }, { "created_at", integer },
	{ "discarded_at", integer }, { "discard_reason" },
};
constexpr ColumnSpec QUESTION_TARGETS[]{ { "id" }, { "question_id" }, { "target_kind" }, { "target_id" } };
constexpr ColumnSpec QUESTION_ANSWERS[]{
	{ "id" }, { "question_id" }, { "text" }, { "answered_via" }, { "card_id" }, { "created_at", integer }, { "answered_by" },
};
constexpr ColumnSpec FEEDBACK[]{
	{ "id" }, { "card_id" }, { "rating" }, { "query_id" }, { "source" }, { "note" }, { "created_at", integer },
};
constexpr ColumnSpec OUTCOMES[]{
	{ "card_id" }, { "adopted_decision" }, { "actual_result" }, { "verdict" }, { "recorded_by" }, { "recorded_via" },
	{ "recorded_at", integer },
};
constexpr ColumnSpec FOLLOWUPS[]{ { "card_id" }, { "discord_message_id" }, { "asked_at", integer }, { "answered_at", integer } };
constexpr ColumnSpec SEAT_PROPOSALS[]{
	{ "card_id" }, { "proposed_seat" }, { "confidence", real }, { "status" }, { "decided_seat" }, { "decided_by" },
	{ "decided_at", integer }, { "created_at", integer },
};
constexpr ColumnSpec SEATS[]{ { "card_id" }, { "seat" }, { "confirmed_by" }, { "confirmed_at", integer } };
constexpr ColumnSpec ELEGANTIA_OUTBOX[]{
	{ "card_id" }, { "state" }, { "probability", real }, { "elegantia_id" }, { "attempts", integer }, { "last_error" },
	{ "created_at", integer }, { "updated_at", integer }, { "sent_at", integer },
};
constexpr ColumnSpec QUERY_LOG[]{
	{ "id" }, { "text" }, { "domain" }, { "visibility" }, { "categories" }, { "top_similarity", real }, { "result_count", integer },
	{ "created_at", integer },
};

constexpr TableSpec TABLES[]{
	{ CATEGORY_TABLE, CATEGORIES },
	{ "clone_cards", CARDS },
	{ "clone_card_revisions", REVISIONS, true },
	{ "clone_vec", VECTORS },
	{ "embedding_meta", EMBEDDING_META },
	{ "embedding_cache", EMBEDDING_CACHE },
	{ "ingest_state", INGEST_STATE },
	{ "distill_runs", RUNS },
	{ "ingest_failures", INGEST_FAILURES },
	{ "questions", QUESTIONS },
	{ "question_targets", QUESTION_TARGETS, true },
	{ "question_answers", QUESTION_ANSWERS },
	{ "card_feedback", FEEDBACK, true },
	{ "card_outcomes", OUTCOMES },
	{ "card_outcome_followups", FOLLOWUPS },
	{ "card_seat_proposals", SEAT_PROPOSALS },
	{ "card_seats", SEATS },
	{ "elegantia_outbox", ELEGANTIA_OUTBOX },
	{ "query_log", QUERY_LOG },
};

}

std::span<const TableSpec> table_specs() { return TABLES; }

}
