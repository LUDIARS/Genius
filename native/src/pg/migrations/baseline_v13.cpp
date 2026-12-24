// Domain: persistence-schema
//SQLite 版 v13 (001〜013 を当てた後) と同じ形の PostgreSQL のスキーマ
//  型の写し方: 時刻 (epoch ms) と件数は BIGINT、REAL は DOUBLE PRECISION、BLOB は BYTEA、JSON の配列は TEXT のまま
//  (Node 版と同じ JSON.stringify の綴りを持つため jsonb にしない) で `IS JSON ARRAY` を CHECK する (PostgreSQL 16 以上)。
//  clone_vec は sqlite-vec の vec0 に代えて pgvector の vector(1024)。索引 (HNSW など) は張らず、
//  検索は全件の正確な距離で行う (Node 版の vec0 と同じ近傍を返すため。近似索引は件数が増えてから判断する)
//  カテゴリの存在の検査は SQLite 版ではトリガー (ALTER で外部キーを足せないため) だが、ここでは本物の外部キーにする
#include "pg/migrations/migrations.hpp"

#include <array>
#include <string_view>

namespace gn::pg {
namespace {

constexpr std::array<std::string_view, 40> STATEMENTS{
	"CREATE EXTENSION IF NOT EXISTS vector",

	R"(CREATE TABLE card_categories (
		name TEXT PRIMARY KEY CHECK (length(trim(name)) > 0),
		description TEXT NOT NULL CHECK (length(trim(description)) > 0),
		created_at BIGINT NOT NULL
	))",

	R"(CREATE TABLE clone_cards (
		id TEXT PRIMARY KEY,
		domain TEXT NOT NULL CHECK (domain IN ('work', 'hobby')),
		visibility TEXT NOT NULL CHECK (visibility IN ('public', 'sensitive')),
		situation TEXT NOT NULL CHECK (length(trim(situation)) > 0),
		judgment TEXT NOT NULL CHECK (length(trim(judgment)) > 0),
		rationale TEXT NOT NULL CHECK (length(trim(rationale)) > 0),
		tags TEXT NOT NULL CHECK (tags IS JSON ARRAY),
		source_ref TEXT NOT NULL CHECK (length(trim(source_ref)) > 0),
		source_tier INTEGER NOT NULL CHECK (source_tier IN (1, 2)),
		confidence DOUBLE PRECISION NOT NULL CHECK (confidence >= 0 AND confidence <= 1),
		superseded_by TEXT NULL,
		created_at BIGINT NOT NULL,
		updated_at BIGINT NOT NULL,
		category TEXT NULL CONSTRAINT clone_cards_category_fkey REFERENCES card_categories(name),
		retired_at BIGINT NULL,
		retired_reason TEXT NULL CHECK (retired_reason IS NULL OR retired_reason = 'feedback'),
		feedback_reset_at BIGINT NULL,
		decided_by TEXT NULL CHECK (decided_by IS NULL OR length(decided_by) BETWEEN 1 AND 64),
		discarded_at BIGINT NULL CHECK (discarded_at IS NULL OR discarded_at > 0),
		discard_reason TEXT NULL CHECK ((discard_reason IS NULL) = (discarded_at IS NULL)
			AND (discard_reason IS NULL OR discard_reason IN ('ended-session')))
	))",
	"CREATE INDEX idx_clone_cards_domain_visibility ON clone_cards(domain, visibility)",
	"CREATE UNIQUE INDEX idx_clone_cards_source_ref ON clone_cards(source_ref)",
	"CREATE INDEX idx_clone_cards_superseded_by ON clone_cards(superseded_by)",
	"CREATE INDEX idx_clone_cards_category ON clone_cards(category)",
	"CREATE INDEX idx_clone_cards_retired_at ON clone_cards(retired_at) WHERE retired_at IS NOT NULL",
	"CREATE INDEX idx_clone_cards_decided_by ON clone_cards(decided_by) WHERE decided_by IS NOT NULL",
	"CREATE INDEX idx_clone_cards_discarded_at ON clone_cards(discarded_at) WHERE discarded_at IS NOT NULL",

	R"(CREATE TABLE clone_card_revisions (
		id TEXT PRIMARY KEY,
		card_id TEXT NOT NULL,
		changed_fields TEXT NOT NULL CHECK (changed_fields IS JSON ARRAY),
		changed_by TEXT NOT NULL CHECK (changed_by IN ('ui', 'api', 'cli')),
		changed_at BIGINT NOT NULL
	))",
	"CREATE INDEX idx_clone_card_revisions_card_id ON clone_card_revisions(card_id)",

	//vec0 と同じく clone_cards への外部キーは張らない (reembed が先に消して入れ直す順を許すため)
	R"(CREATE TABLE clone_vec (
		card_id TEXT PRIMARY KEY,
		embedding vector(1024) NOT NULL
	))",

	R"(CREATE TABLE distill_runs (
		id TEXT PRIMARY KEY,
		source TEXT NOT NULL,
		files_processed BIGINT NOT NULL DEFAULT 0,
		cards_created BIGINT NOT NULL DEFAULT 0,
		cards_merged BIGINT NOT NULL DEFAULT 0,
		skipped BIGINT NOT NULL DEFAULT 0,
		started_at BIGINT NOT NULL,
		finished_at BIGINT NULL,
		notes TEXT NULL
	))",

	R"(CREATE TABLE embedding_meta (
		model TEXT PRIMARY KEY,
		dim INTEGER NOT NULL CHECK (dim > 0),
		is_active INTEGER NOT NULL CHECK (is_active IN (0, 1))
	))",
	"CREATE UNIQUE INDEX idx_embedding_meta_one_active ON embedding_meta(is_active) WHERE is_active = 1",

	R"(CREATE TABLE embedding_cache (
		model TEXT NOT NULL,
		dim INTEGER NOT NULL CHECK (dim > 0),
		format_version INTEGER NOT NULL CHECK (format_version > 0),
		text_sha256 TEXT NOT NULL CHECK (length(text_sha256) = 64),
		embedding BYTEA NOT NULL,
		created_at BIGINT NOT NULL,
		PRIMARY KEY (model, dim, format_version, text_sha256)
	))",

	R"(CREATE TABLE ingest_state (
		source TEXT PRIMARY KEY CHECK (source IN (
			'memory', 'session-logs', 'channel-archives', 'review', 'memoria', 'claude-jsonl', 'codex-jsonl'
		)),
		cursor TEXT NOT NULL,
		updated_at BIGINT NOT NULL
	))",

	//native_id: reader 私有の安定 ID (review の manifest locator / Memoria の API パス)
	R"(CREATE TABLE ingest_failures (
		source TEXT NOT NULL CHECK (source IN (
			'memory', 'session-logs', 'channel-archives', 'review', 'memoria', 'claude-jsonl', 'codex-jsonl'
		)),
		locator TEXT NOT NULL CHECK (length(trim(locator)) > 0),
		mtime_ms BIGINT NOT NULL CHECK (mtime_ms >= 0),
		native_id TEXT NULL,
		run_id TEXT NOT NULL,
		error_kind TEXT NOT NULL CHECK (length(trim(error_kind)) > 0),
		error_message TEXT NOT NULL,
		failed_at BIGINT NOT NULL,
		resolved_at BIGINT NULL,
		PRIMARY KEY (source, locator)
	))",
	"CREATE INDEX idx_ingest_failures_unresolved ON ingest_failures(source) WHERE resolved_at IS NULL",

	R"(CREATE TABLE query_log (
		id TEXT PRIMARY KEY,
		text TEXT NOT NULL,
		domain TEXT NULL CHECK (domain IN ('work', 'hobby')),
		visibility TEXT NULL CHECK (visibility IN ('public', 'sensitive')),
		categories TEXT NULL,
		top_similarity DOUBLE PRECISION NULL,
		result_count BIGINT NOT NULL,
		created_at BIGINT NOT NULL
	))",
	"CREATE INDEX idx_query_log_created_at ON query_log(created_at)",

	R"(CREATE TABLE questions (
		id TEXT PRIMARY KEY,
		question TEXT NOT NULL,
		context TEXT NOT NULL,
		category TEXT NOT NULL REFERENCES card_categories(name),
		domain TEXT NOT NULL CHECK (domain IN ('work', 'hobby')),
		visibility TEXT NOT NULL CHECK (visibility IN ('public', 'sensitive')),
		gap_kind TEXT NOT NULL CHECK (gap_kind IN (
			'low-confidence', 'contradiction', 'category-gap', 'retrieval-miss', 'curation'
		)),
		status TEXT NOT NULL DEFAULT 'open' CHECK (status IN ('open', 'answered', 'dismissed', 'discarded')),
		asked_at BIGINT NULL,
		answered_at BIGINT NULL,
		discord_message_id TEXT NULL,
		created_at BIGINT NOT NULL,
		discarded_at BIGINT NULL CHECK (discarded_at IS NULL OR discarded_at > 0),
		discard_reason TEXT NULL CHECK (discard_reason IS NULL OR discard_reason IN ('ended-session')),
		CHECK ((status = 'discarded') = (discarded_at IS NOT NULL)),
		CHECK ((discard_reason IS NULL) = (discarded_at IS NULL))
	))",
	"CREATE INDEX idx_questions_status ON questions(status)",

	R"(CREATE TABLE question_targets (
		id TEXT PRIMARY KEY,
		question_id TEXT NOT NULL REFERENCES questions(id),
		target_kind TEXT NOT NULL CHECK (target_kind IN ('card', 'card-context', 'card-pair', 'query_log', 'category')),
		target_id TEXT NOT NULL
	))",
	"CREATE INDEX idx_question_targets_question_id ON question_targets(question_id)",
	R"(CREATE UNIQUE INDEX idx_question_targets_dedupe ON question_targets(target_kind, target_id)
		WHERE target_kind IN ('card', 'card-pair', 'query_log', 'category'))",

	R"(CREATE TABLE question_answers (
		id TEXT PRIMARY KEY,
		question_id TEXT NOT NULL REFERENCES questions(id),
		text TEXT NOT NULL,
		answered_via TEXT NOT NULL CHECK (answered_via IN ('ui', 'discord')),
		card_id TEXT NULL REFERENCES clone_cards(id),
		created_at BIGINT NOT NULL,
		answered_by TEXT NULL CHECK (answered_by IS NULL OR length(answered_by) BETWEEN 1 AND 64)
	))",
	"CREATE INDEX idx_question_answers_question_id ON question_answers(question_id)",

	//query_id: 由来クエリ。query_log は保持期間で消えるので外部キーは張らない
	R"(CREATE TABLE card_feedback (
		id TEXT PRIMARY KEY,
		card_id TEXT NOT NULL REFERENCES clone_cards(id) ON DELETE CASCADE,
		rating TEXT NOT NULL CHECK (rating IN ('great', 'good', 'poor', 'not-in-case')),
		query_id TEXT NULL CHECK (query_id IS NULL OR length(query_id) BETWEEN 1 AND 64),
		source TEXT NULL CHECK (source IS NULL OR length(source) BETWEEN 1 AND 256),
		note TEXT NULL CHECK (note IS NULL OR length(note) BETWEEN 1 AND 4096),
		created_at BIGINT NOT NULL
	))",
	"CREATE INDEX idx_card_feedback_card ON card_feedback(card_id, created_at)",

	R"(CREATE TABLE card_outcomes (
		card_id TEXT PRIMARY KEY REFERENCES clone_cards(id) ON DELETE CASCADE,
		adopted_decision TEXT NOT NULL CHECK (length(adopted_decision) BETWEEN 1 AND 16384),
		actual_result TEXT NOT NULL CHECK (length(actual_result) BETWEEN 1 AND 16384),
		verdict TEXT NOT NULL CHECK (verdict IN ('match', 'mismatch')),
		recorded_by TEXT NOT NULL CHECK (length(recorded_by) BETWEEN 1 AND 64),
		recorded_via TEXT NOT NULL CHECK (recorded_via IN ('api', 'ui', 'cli', 'discord')),
		recorded_at BIGINT NOT NULL
	))",

	R"(CREATE TABLE card_outcome_followups (
		card_id TEXT PRIMARY KEY REFERENCES clone_cards(id) ON DELETE CASCADE,
		discord_message_id TEXT NOT NULL UNIQUE CHECK (length(discord_message_id) BETWEEN 1 AND 64),
		asked_at BIGINT NOT NULL,
		answered_at BIGINT NULL
	))",
	"CREATE INDEX idx_card_outcome_followups_open ON card_outcome_followups(asked_at) WHERE answered_at IS NULL",

	R"(CREATE TABLE card_seat_proposals (
		card_id TEXT PRIMARY KEY REFERENCES clone_cards(id) ON DELETE CASCADE,
		proposed_seat TEXT NULL CHECK (proposed_seat IS NULL OR proposed_seat IN ('quality', 'team', 'pm', 'adjuster', 'engagement', 'po', 'ad', 'architecture', 'devops')),
		confidence DOUBLE PRECISION NOT NULL CHECK (confidence >= 0 AND confidence <= 1),
		status TEXT NOT NULL CHECK (status IN ('proposed', 'confirmed', 'rejected')),
		decided_seat TEXT NULL CHECK (decided_seat IS NULL OR decided_seat IN ('quality', 'team', 'pm', 'adjuster', 'engagement', 'po', 'ad', 'architecture', 'devops')),
		decided_by TEXT NULL CHECK (decided_by IS NULL OR length(decided_by) BETWEEN 1 AND 64),
		decided_at BIGINT NULL,
		created_at BIGINT NOT NULL,
		CHECK ((status = 'proposed') = (decided_by IS NULL AND decided_at IS NULL))
	))",
	"CREATE INDEX idx_card_seat_proposals_status ON card_seat_proposals(status, created_at)",

	R"(CREATE TABLE card_seats (
		card_id TEXT PRIMARY KEY REFERENCES clone_cards(id) ON DELETE CASCADE,
		seat TEXT NOT NULL CHECK (seat IN ('quality', 'team', 'pm', 'adjuster', 'engagement', 'po', 'ad', 'architecture', 'devops')),
		confirmed_by TEXT NOT NULL CHECK (length(confirmed_by) BETWEEN 1 AND 64),
		confirmed_at BIGINT NOT NULL
	))",
	"CREATE INDEX idx_card_seats_seat ON card_seats(seat)",

	R"(CREATE TABLE elegantia_outbox (
		card_id TEXT PRIMARY KEY REFERENCES clone_cards(id) ON DELETE CASCADE,
		state TEXT NOT NULL CHECK (state IN ('pending-classify', 'pending-send', 'sent', 'rejected', 'skipped')),
		probability DOUBLE PRECISION NULL CHECK (probability IS NULL OR (probability >= 0 AND probability <= 1)),
		elegantia_id TEXT NULL CHECK (elegantia_id IS NULL OR length(elegantia_id) BETWEEN 1 AND 128),
		attempts INTEGER NOT NULL DEFAULT 0 CHECK (attempts >= 0),
		last_error TEXT NULL,
		created_at BIGINT NOT NULL,
		updated_at BIGINT NOT NULL,
		sent_at BIGINT NULL,
		CHECK ((state = 'sent') = (elegantia_id IS NOT NULL))
	))",
	R"(CREATE INDEX idx_elegantia_outbox_pending ON elegantia_outbox(created_at, card_id)
		WHERE state IN ('pending-classify', 'pending-send'))",
};

}

const PgMigration& baseline_v13() {
	static const PgMigration migration{ 13, "baseline_from_sqlite_v13", STATEMENTS };
	return migration;
}

}
