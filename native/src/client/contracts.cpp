// Domain: http-api
//@spec HTTP API (port 4230, Hono)
#include "client/contracts.hpp"

#include <array>
#include <limits>

#include "api/input_reader.hpp"
#include "domain/card.hpp"
#include "domain/category.hpp"
#include "domain/feedback.hpp"
#include "readers/source_reader.hpp"

namespace gn::client {
namespace {

using api::InputReader;
using json::Value;

constexpr std::size_t MAX_QUERY_TEXT_LENGTH = 100'000;
constexpr std::size_t MAX_QUERY_CATEGORIES = 32;
constexpr std::size_t MAX_ID_LENGTH = 64;
constexpr std::array<std::string_view, 4> INGEST_RUN_STATUSES = { "running", "completed", "completed-with-errors", "failed" };

//1 つの object を読み、通った項目を out に入れていく。項目の並びは読んだ順
class ObjectReader {
public:
	ObjectReader(InputReader& reader, const Value* value, std::string path) : reader_(reader), path_(std::move(path)) {
		reader_.at(path_);
		if (value == nullptr) {
			reader_.fail("Invalid input: expected object, received undefined");
		} else {
			object_ = reader_.object(*value);
		}
	}
	explicit operator bool() const { return object_ != nullptr; }
	//項目の値。無ければ nullptr。読む場所をその項目にする
	const Value* at(std::string_view key) {
		reader_.at(path_of(key));
		return object_->find(key);
	}
	std::string path_of(std::string_view key) const { return path_.empty() ? std::string(key) : path_ + "." + std::string(key); }

	void string(const char* key, std::size_t min = 0) { put(key, reader_.string(at(key), min)); }
	void text(const char* key, std::optional<std::size_t> max) { put(key, reader_.text(at(key), max)); }
	void optional_text(const char* key, std::size_t max) {
		if (const Value* value = at(key)) put(key, reader_.text(value, max));
	}
	template <class Options>
	void one_of(const char* key, const Options& options) { put(key, reader_.one_of(at(key), options)); }
	template <class Options>
	void optional_one_of(const char* key, const Options& options) {
		if (const Value* value = at(key)) put(key, reader_.one_of(value, options));
	}
	void boolean(const char* key) { put(key, reader_.boolean(at(key))); }
	void number(const char* key, double min, double max = std::numeric_limits<double>::infinity()) { put(key, reader_.number(at(key), min, max)); }
	void integer(const char* key, const api::IntegerRange& range) { put_integer(key, reader_.integer(at(key), range)); }
	void nullable_string(const char* key) {
		const Value* value = at(key);
		if (api::is_null(value)) out.set(key, Value());
		else put(key, reader_.string(value));
	}
	void nullable_integer(const char* key, const api::IntegerRange& range) {
		const Value* value = at(key);
		if (api::is_null(value)) out.set(key, Value());
		else put_integer(key, reader_.integer(value, range));
	}
	void nullable_number(const char* key) {
		constexpr double INF = std::numeric_limits<double>::infinity();
		const Value* value = at(key);
		if (api::is_null(value)) out.set(key, Value());
		else put(key, reader_.number(value, -INF, INF));
	}
	bool has(std::string_view key) const { return object_->find(key) != nullptr; }
	void reject_unknown_keys(std::initializer_list<std::string_view> known) {
		reader_.at(path_);
		reader_.reject_unknown_keys(*object_, known);
	}
	//配列の要素を 1 つずつ read(要素, 場所) で読む
	template <class Read>
	void array(const char* key, std::size_t min, std::optional<std::size_t> max, Read read) {
		const Value::Array* items = reader_.array(at(key), min, max);
		if (items == nullptr) return;
		Value::Array values;
		values.reserve(items->size());
		for (std::size_t i = 0; i < items->size(); ++i) values.push_back(read((*items)[i], path_of(key) + "." + std::to_string(i)));
		reader_.at(path_of(key));
		reader_.check_size(*items, min, max);
		out.set(key, Value(std::move(values)));
	}

	Value out = Value::object();

private:
	template <class T>
	void put(const char* key, std::optional<T> value) {
		if (value) out.set(key, Value(std::move(*value)));
	}
	void put_integer(const char* key, std::optional<std::int64_t> value) {
		if (value) out.set(key, Value(static_cast<double>(*value)));
	}

	InputReader& reader_;
	std::string path_;
	const Value* object_ = nullptr;
};

//配列の要素の文字列 (trim して 1〜max 文字)
auto text_item(InputReader& reader, std::size_t max) {
	return [&reader, max](const Value& item, const std::string& path) {
		reader.at(path);
		return Value(reader.text(&item, max).value_or(""));
	};
}

Value read_scored_card(InputReader& reader, const Value& value, const std::string& path) {
	ObjectReader card(reader, &value, path);
	if (!card) return {};
	card.string("id", 1);
	card.one_of("domain", domain::CARD_DOMAINS);
	card.one_of("visibility", domain::CARD_VISIBILITIES);
	if (api::is_null(card.at("category"))) card.out.set("category", Value());
	else card.text("category", domain::MAX_CATEGORY_NAME_LENGTH);
	card.text("situation", domain::MAX_CARD_TEXT_LENGTH);
	card.text("judgment", domain::MAX_CARD_TEXT_LENGTH);
	card.text("rationale", domain::MAX_CARD_TEXT_LENGTH);
	card.array("tags", 0, domain::MAX_CARD_TAG_COUNT, text_item(reader, domain::MAX_CARD_TAG_LENGTH));
	card.string("sourceRef");
	const Value* tier = card.at("sourceTier");
	if (tier != nullptr && tier->is_number() && (tier->as_number() == 1 || tier->as_number() == 2)) card.out.set("sourceTier", *tier);
	else reader.fail("Invalid input");
	card.number("confidence", 0, 1);
	//2026-09 にサーバが足した項目。古いサーバは返さない
	if (card.has("decidedBy")) card.nullable_string("decidedBy");
	card.nullable_string("supersededBy");
	card.nullable_integer("retiredAt", { .min = 0, .exclusive_min = true });
	if (card.has("discardedAt")) card.nullable_integer("discardedAt", { .min = 0, .exclusive_min = true });
	if (card.has("discardReason")) card.nullable_string("discardReason");
	card.integer("createdAt", { .min = 0 });
	card.integer("updatedAt", { .min = 0 });
	card.number("score", -std::numeric_limits<double>::infinity());
	return std::move(card.out);
}

Value read_query_result(InputReader& reader, const Value& value, const std::string& path) {
	ObjectReader result(reader, &value, path);
	if (!result) return {};
	result.array("cards", 0, std::nullopt, [&reader](const Value& card, const std::string& at) { return read_scored_card(reader, card, at); });
	result.number("tookMs", 0);
	return std::move(result.out);
}

InputReader response_reader() { return InputReader("response"); }

Value checked(InputReader& reader, Value value) {
	if (reader.failed()) throw ResponseContractError(reader.joined());
	return value;
}

Value checked_input(InputReader& reader, Value value) {
	if (reader.failed()) throw ClientInputError(reader.joined());
	return value;
}

}

Value parse_query_input(const Value& input) {
	InputReader reader("input");
	ObjectReader object(reader, &input, "");
	if (object) {
		object.text("text", MAX_QUERY_TEXT_LENGTH);
		object.optional_one_of("domain", domain::CARD_DOMAINS);
		object.optional_one_of("visibility", domain::CARD_VISIBILITIES);
		if (object.has("categories")) object.array("categories", 1, MAX_QUERY_CATEGORIES, text_item(reader, domain::MAX_CATEGORY_NAME_LENGTH));
		if (object.has("k")) object.integer("k", { .min = 1, .max = 100 });
		object.reject_unknown_keys({ "text", "domain", "visibility", "categories", "k" });
	}
	return checked_input(reader, std::move(object.out));
}

Value parse_feedback_input(const Value& input) {
	InputReader reader("input");
	ObjectReader object(reader, &input, "");
	if (object) {
		object.text("cardId", MAX_ID_LENGTH);
		object.one_of("rating", domain::CARD_FEEDBACK_RATINGS);
		object.optional_text("queryId", MAX_ID_LENGTH);
		object.optional_text("source", domain::MAX_FEEDBACK_SOURCE_LENGTH);
		object.optional_text("note", domain::MAX_FEEDBACK_NOTE_LENGTH);
		object.reject_unknown_keys({ "cardId", "rating", "queryId", "source", "note" });
	}
	return checked_input(reader, std::move(object.out));
}

Value parse_query_result(const Value& body) {
	InputReader reader = response_reader();
	Value result = read_query_result(reader, body, "");
	return checked(reader, std::move(result));
}

Value parse_query_batch_result(const Value& body) {
	InputReader reader = response_reader();
	ObjectReader object(reader, &body, "");
	if (object) {
		object.array("results", 0, std::nullopt, [&reader](const Value& item, const std::string& path) { return read_query_result(reader, item, path); });
	}
	return checked(reader, std::move(object.out));
}

Value parse_feedback_result(const Value& body) {
	InputReader reader = response_reader();
	ObjectReader object(reader, &body, "");
	if (object) {
		object.string("id");
		ObjectReader summary(reader, object.at("summary"), "summary");
		if (summary) {
			for (const char* key : { "great", "good", "poor", "notInCase" }) summary.integer(key, { .min = 0 });
			object.out.set("summary", std::move(summary.out));
		}
		object.boolean("archived");
	}
	return checked(reader, std::move(object.out));
}

Value parse_ingest_run(const Value& body) {
	InputReader reader = response_reader();
	ObjectReader run(reader, &body, "");
	if (run) {
		run.string("id", 1);
		run.array("sources", 0, std::nullopt, [&reader](const Value& item, const std::string& path) {
			reader.at(path);
			return Value(reader.one_of(&item, readers::SOURCE_NAMES).value_or(""));
		});
		run.one_of("status", INGEST_RUN_STATUSES);
		for (const char* key : { "filesProcessed", "cardsCreated", "cardsMerged", "skipped", "failedDocuments" }) run.integer(key, { .min = 0 });
		const Value* elegantia = run.at("elegantia");
		if (elegantia == nullptr || elegantia->is_null()) {
			run.out.set("elegantia", Value());
		} else {
			ObjectReader counts(reader, elegantia, "elegantia");
			if (counts) {
				counts.integer("registered", { .min = 0 });
				counts.integer("failed", { .min = 0 });
				run.out.set("elegantia", std::move(counts.out));
			}
		}
		run.number("startedAt", -std::numeric_limits<double>::infinity());
		run.nullable_number("finishedAt");
		run.nullable_string("error");
		run.integer("unresolvedFailures", { .min = 0 });
	}
	return checked(reader, std::move(run.out));
}

bool is_ingest_run_finished(std::string_view status) { return status != "running"; }
bool is_ingest_run_successful(std::string_view status) { return status == "completed" || status == "completed-with-errors"; }

Value to_public_query_result(const Value& result) {
	Value::Array cards;
	for (const Value& card : result.find("cards")->as_array()) {
		if (card.find("visibility")->as_string() != "public") throw std::logic_error("Public Genius surface received a non-public card");
		Value out = Value::object();
		for (const char* key : { "domain", "visibility", "category", "situation", "judgment", "rationale", "tags", "confidence", "score" }) {
			out.set(key, *card.find(key));
		}
		cards.push_back(std::move(out));
	}
	Value out = Value::object();
	out.set("cards", Value(std::move(cards)));
	out.set("tookMs", *result.find("tookMs"));
	return out;
}

}
