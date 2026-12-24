// Domain: active-questioning
#include "questions/pg_question_repository.hpp"

#include <stdexcept>
#include <utility>

#include "domain/safe_integer.hpp"
#include "pg/values.hpp"
#include "questions/question_errors.hpp"
#include "questions/question_schema.hpp"

namespace gn::questions {

PgQuestionRepository::PgQuestionRepository(pg::Session& session, PgQuestionRepositoryOptions options)
	: session_(session),
	  clock_(options.clock ? std::move(options.clock) : clock::Clock(clock::now_ms)),
	  id_factory_(options.id_factory ? std::move(options.id_factory) : ids::IdFactory(ids::ulid)) {}

std::int64_t PgQuestionRepository::open_count() {
	const auto rows = session_.query("SELECT count(*) AS count FROM questions WHERE status = 'open'");
	if (rows.empty()) throw std::runtime_error("Question count query returned no row");
	return pg::required_int(rows[0], 0, "count");
}

bool PgQuestionRepository::has_target(const QuestionTarget& target) {
	const QuestionTarget normalized = parse_question_target(target);
	if (!is_dedupe_target_kind(normalized.kind)) return false;
	return !session_.query("SELECT 1 AS one FROM question_targets WHERE target_kind = $1 AND target_id = $2 LIMIT 1", { normalized.kind, normalized.id }).empty();
}

QuestionRecord PgQuestionRepository::create_open(const GeneratedQuestion& input, std::int64_t max_open) {
	if (!domain::is_positive_safe_integer(max_open)) throw std::invalid_argument("maxOpen must be a positive integer");
	QuestionRecord record;
	static_cast<GeneratedQuestion&>(record) = parse_generated_question(input);
	record.id = id_factory_();
	record.status = "open";
	record.created_at = clock_();

	return session_.transaction([&] {
		session_.execute("LOCK TABLE questions IN EXCLUSIVE MODE");
		if (open_count() >= max_open) throw QuestionCapacityError(max_open);
		for (const auto& target : record.targets) {
			if (has_target(target)) throw QuestionTargetAlreadyAskedError(target);
		}
		pg::Params params;
		params.text(record.id).text(record.question).text(record.context).text(record.category).text(record.domain).text(record.visibility)
			.text(record.gap_kind).integer(record.created_at);
		session_.execute(
			"INSERT INTO questions(\n"
			"  id, question, context, category, domain, visibility, gap_kind, status,\n"
			"  asked_at, answered_at, discord_message_id, created_at\n"
			") VALUES ($1, $2, $3, $4, $5, $6, $7, 'open', NULL, NULL, NULL, $8)",
			params.views());
		for (const auto& target : record.targets) {
			session_.execute("INSERT INTO question_targets(id, question_id, target_kind, target_id) VALUES ($1, $2, $3, $4)",
				{ id_factory_(), record.id, target.kind, target.id });
		}
		return record;
	});
}

}
