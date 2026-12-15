#include "questions/pg_question_queue_repository.hpp"

#include <algorithm>
#include <map>
#include <stdexcept>
#include <utility>

#include "domain/card_schema.hpp"
#include "domain/validation_error.hpp"
#include "pg/values.hpp"
#include "questions/question_errors.hpp"
#include "text/js_string.hpp"

namespace gn::questions {
namespace {

constexpr const char* QUESTION_COLUMNS =
	"id, question, context, category, domain, visibility, gap_kind, status, asked_at, answered_at, discord_message_id, created_at, discarded_at, discard_reason";
constexpr const char* ANSWER_COLUMNS = "id, question_id, text, answered_via, answered_by, card_id, created_at";

template <std::size_t N>
std::string in_vocabulary(std::string value, const std::array<std::string_view, N>& vocabulary, const char* field) {
	if (std::ranges::find(vocabulary, value) == vocabulary.end()) throw domain::ValidationError(std::string(field) + ": invalid option: " + value);
	return value;
}

std::string answer_text(std::string_view value) {
	std::string trimmed = text::js_trim(value);
	if (trimmed.empty()) throw domain::ValidationError("text must not be empty");
	if (text::utf16_length(trimmed) > MAX_QUESTION_TEXT_LENGTH) {
		throw domain::ValidationError("text must be at most " + std::to_string(MAX_QUESTION_TEXT_LENGTH) + " characters");
	}
	return trimmed;
}

QuestionAnswerRecord map_answer(const portus::DbRow& row) {
	return QuestionAnswerRecord{
		.id = pg::required_text(row, 0, "id"),
		.question_id = pg::required_text(row, 1, "question_id"),
		.text = pg::required_text(row, 2, "text"),
		.answered_via = in_vocabulary(pg::required_text(row, 3, "answered_via"), ANSWERED_VIA, "answeredVia"),
		.answered_by = pg::optional_text(row, 4, "answered_by"),
		.card_id = pg::optional_text(row, 5, "card_id"),
		.created_at = pg::required_int(row, 6, "created_at"),
	};
}

std::string placeholders_for(std::size_t count) {
	std::string out;
	for (std::size_t i = 0; i < count; ++i) out += (i == 0 ? "$" : ", $") + std::to_string(i + 1);
	return out;
}

}

PgQuestionQueueRepository::PgQuestionQueueRepository(pg::Session& session, PgQuestionQueueRepositoryOptions options)
	: session_(session),
	  clock_(options.clock ? std::move(options.clock) : clock::Clock(clock::now_ms)),
	  id_factory_(options.id_factory ? std::move(options.id_factory) : ids::IdFactory(ids::ulid)) {}

std::vector<QuestionQueueEntry> PgQuestionQueueRepository::list(const ListQuestionsInput& input) {
	pg::Params params;
	if (!input.status) {
		params.integer(input.limit).integer(input.offset);
		return hydrate(session_.query(std::string("SELECT ") + QUESTION_COLUMNS + " FROM questions WHERE status <> 'discarded'\n"
			" ORDER BY created_at DESC, id COLLATE \"C\" DESC LIMIT $1 OFFSET $2", params.views()));
	}
	params.text(in_vocabulary(*input.status, QUESTION_STATUSES, "status")).integer(input.limit).integer(input.offset);
	return hydrate(session_.query(std::string("SELECT ") + QUESTION_COLUMNS + " FROM questions WHERE status = $1\n"
		" ORDER BY created_at DESC, id COLLATE \"C\" DESC LIMIT $2 OFFSET $3", params.views()));
}

std::optional<QuestionQueueEntry> PgQuestionQueueRepository::get(const std::string& id) {
	auto entries = hydrate(session_.query(std::string("SELECT ") + QUESTION_COLUMNS + " FROM questions WHERE id = $1", { id }));
	if (entries.empty()) return std::nullopt;
	return std::move(entries.front());
}

std::vector<QuestionQueueEntry> PgQuestionQueueRepository::list_unasked(std::int64_t limit) {
	pg::Params params;
	params.integer(limit);
	//同じ created_at の中は id のバイト順 (SQLite 版は rowid 順。質問の時計はミリ秒なので、重なるのは同じミリ秒に作ったときだけ)
	return hydrate(session_.query(std::string("SELECT ") + QUESTION_COLUMNS + " FROM questions\n"
		" WHERE status = 'open' AND asked_at IS NULL AND gap_kind <> 'contradiction'\n"
		" ORDER BY created_at ASC, id COLLATE \"C\" ASC LIMIT $1", params.views()));
}

std::optional<QuestionQueueEntry> PgQuestionQueueRepository::find_by_discord_message_id(const std::string& discord_message_id) {
	auto entries = hydrate(session_.query(std::string("SELECT ") + QUESTION_COLUMNS + " FROM questions WHERE discord_message_id = $1\n"
		" ORDER BY created_at ASC, id COLLATE \"C\" ASC LIMIT 1", { discord_message_id }));
	if (entries.empty()) return std::nullopt;
	return std::move(entries.front());
}

std::optional<std::int64_t> PgQuestionQueueRepository::earliest_outstanding_asked_at() {
	const auto rows = session_.query("SELECT MIN(asked_at) AS asked_at FROM questions WHERE status = 'open' AND asked_at IS NOT NULL");
	return pg::optional_int(rows.at(0), 0, "asked_at");
}

QuestionAnswerRecord PgQuestionQueueRepository::record_answer(const RecordAnswerInput& input) {
	const std::string text = answer_text(input.text);
	const std::string answered_via = in_vocabulary(input.answered_via, ANSWERED_VIA, "answeredVia");
	const std::optional<std::string> answered_by =
		input.answered_by ? std::optional<std::string>(domain::parse_decision_author(*input.answered_by)) : std::nullopt;
	return session_.transaction([&] {
		const std::string status = require_status_for_update(input.question_id);
		if (status != "open") throw QuestionNotOpenError(input.question_id, status);
		if (auto pending = pending_answer(input.question_id)) {
			if (pending->text != text || pending->answered_via != answered_via || pending->answered_by != answered_by) {
				throw QuestionAnswerPendingError(input.question_id);
			}
			return std::move(*pending);
		}
		QuestionAnswerRecord record{
			.id = id_factory_(),
			.question_id = input.question_id,
			.text = text,
			.answered_via = answered_via,
			.answered_by = answered_by,
			.card_id = std::nullopt,
			.created_at = clock_(),
		};
		pg::Params params;
		params.text(record.id).text(record.question_id).text(record.text).text(record.answered_via).text(record.answered_by).integer(record.created_at);
		session_.execute(
			"INSERT INTO question_answers(id, question_id, text, answered_via, answered_by, card_id, created_at)\n"
			"VALUES ($1, $2, $3, $4, $5, NULL, $6)",
			params.views());
		return record;
	});
}

QuestionAnswerRecord PgQuestionQueueRepository::complete_answer(const std::string& answer_id, const std::string& card_id) {
	return session_.transaction([&] {
		const auto rows = session_.query(std::string("SELECT ") + ANSWER_COLUMNS + " FROM question_answers WHERE id = $1 FOR UPDATE", { answer_id });
		if (rows.empty()) throw std::runtime_error("Question answer not found: " + answer_id);
		QuestionAnswerRecord answer = map_answer(rows[0]);
		if (answer.card_id) {
			if (*answer.card_id != card_id) throw std::runtime_error("Question answer " + answer_id + " is already linked to another card");
			return answer;
		}
		const std::string status = require_status_for_update(answer.question_id);
		if (status != "open") throw QuestionNotOpenError(answer.question_id, status);
		session_.execute("UPDATE question_answers SET card_id = $1 WHERE id = $2", { card_id, answer_id });
		pg::Params params;
		params.integer(clock_()).text(answer.question_id);
		session_.execute("UPDATE questions SET status = 'answered', answered_at = $1 WHERE id = $2", params.views());
		answer.card_id = card_id;
		return answer;
	});
}

void PgQuestionQueueRepository::dismiss(const std::string& id) {
	session_.transaction([&] {
		const std::string status = require_status_for_update(id);
		if (status != "open") throw QuestionNotOpenError(id, status);
		if (pending_answer(id)) throw QuestionAnswerPendingError(id);
		session_.execute("UPDATE questions SET status = 'dismissed' WHERE id = $1", { id });
	});
}

bool PgQuestionQueueRepository::discard(const std::string& id, const std::string& reason) {
	const std::string parsed_reason = domain::parse_discard_reason(reason);
	const std::int64_t now = clock_();
	//質問の行を先に押さえ、回答の有無は押さえた後の文で見る (並んで保存された回答を見落として「回答があるのに discard」にしない)
	return session_.transaction([&] {
		if (session_.query("SELECT id FROM questions WHERE id = $1 FOR UPDATE", { id }).empty()) return false;
		pg::Params params;
		params.integer(now).text(parsed_reason).text(id);
		return !session_.query(
			"UPDATE questions\n"
			"   SET status = 'discarded', discarded_at = $1, discard_reason = $2\n"
			" WHERE id = $3 AND status = 'open'\n"
			"   AND NOT EXISTS (SELECT 1 FROM question_answers WHERE question_id = $3)\n"
			"RETURNING id",
			params.views()).empty();
	});
}

void PgQuestionQueueRepository::mark_asked(const std::string& id, const std::string& discord_message_id, std::optional<std::int64_t> asked_at) {
	pg::Params params;
	params.integer(asked_at ? *asked_at : clock_()).text(discord_message_id).text(id);
	if (session_.query("UPDATE questions SET asked_at = $1, discord_message_id = $2 WHERE id = $3 RETURNING id", params.views()).empty()) {
		throw QuestionNotFoundError(id);
	}
}

std::string PgQuestionQueueRepository::require_status_for_update(const std::string& id) {
	const auto rows = session_.query("SELECT status FROM questions WHERE id = $1 FOR UPDATE", { id });
	if (rows.empty()) throw QuestionNotFoundError(id);
	return in_vocabulary(pg::required_text(rows[0], 0, "status"), QUESTION_STATUSES, "status");
}

std::optional<QuestionAnswerRecord> PgQuestionQueueRepository::pending_answer(const std::string& question_id) {
	const auto rows = session_.query(std::string("SELECT ") + ANSWER_COLUMNS + " FROM question_answers\n"
		" WHERE question_id = $1 AND card_id IS NULL ORDER BY created_at ASC, id COLLATE \"C\" ASC LIMIT 1", { question_id });
	if (rows.empty()) return std::nullopt;
	return map_answer(rows[0]);
}

std::vector<QuestionQueueEntry> PgQuestionQueueRepository::hydrate(const std::vector<portus::DbRow>& rows) {
	std::vector<QuestionQueueEntry> entries;
	if (rows.empty()) return entries;
	pg::Params ids;
	for (const auto& row : rows) ids.text(pg::required_text(row, 0, "id"));
	const std::string placeholders = placeholders_for(rows.size());
	const auto answer_rows = session_.query(std::string("SELECT ") + ANSWER_COLUMNS + " FROM question_answers WHERE question_id IN (" + placeholders + ")\n"
		" ORDER BY created_at ASC, id COLLATE \"C\" ASC", ids.views());
	const auto target_rows = session_.query("SELECT question_id, target_kind, target_id FROM question_targets WHERE question_id IN (" + placeholders + ")\n"
		" ORDER BY seq ASC", ids.views());

	std::map<std::string, std::vector<QuestionAnswerRecord>> answers;
	for (const auto& row : answer_rows) {
		auto answer = map_answer(row);
		std::string key = answer.question_id;
		answers[key].push_back(std::move(answer));
	}
	std::map<std::string, std::vector<QuestionTarget>> targets;
	std::map<std::string, std::pair<std::string, std::string>> pairs;
	for (const auto& row : target_rows) {
		const std::string& question_id = pg::required_text(row, 0, "question_id");
		QuestionTarget target{ .kind = pg::required_text(row, 1, "target_kind"), .id = pg::required_text(row, 2, "target_id") };
		if (target.kind == "card-pair") pairs.insert_or_assign(question_id, split_card_pair_id(target.id));
		targets[question_id].push_back(std::move(target));
	}

	entries.reserve(rows.size());
	for (const auto& row : rows) {
		QuestionQueueEntry entry;
		entry.id = pg::required_text(row, 0, "id");
		entry.question = pg::required_text(row, 1, "question");
		entry.context = pg::required_text(row, 2, "context");
		entry.category = pg::required_text(row, 3, "category");
		entry.domain = pg::required_text(row, 4, "domain");
		entry.visibility = pg::required_text(row, 5, "visibility");
		entry.gap_kind = pg::required_text(row, 6, "gap_kind");
		entry.status = in_vocabulary(pg::required_text(row, 7, "status"), QUESTION_STATUSES, "status");
		entry.asked_at = pg::optional_int(row, 8, "asked_at");
		entry.answered_at = pg::optional_int(row, 9, "answered_at");
		entry.discord_message_id = pg::optional_text(row, 10, "discord_message_id");
		entry.created_at = pg::required_int(row, 11, "created_at");
		entry.discarded_at = pg::optional_int(row, 12, "discarded_at");
		if (auto reason = pg::optional_text(row, 13, "discard_reason")) entry.discard_reason = domain::parse_discard_reason(*reason);
		if (auto found = targets.find(entry.id); found != targets.end()) entry.targets = std::move(found->second);
		if (auto found = answers.find(entry.id); found != answers.end()) entry.answers = std::move(found->second);
		if (auto found = pairs.find(entry.id); found != pairs.end()) entry.pair_card_ids = found->second;
		entries.push_back(std::move(entry));
	}
	return entries;
}

}
