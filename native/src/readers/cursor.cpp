// Domain: source-readers
#include "readers/cursor.hpp"

#include <cmath>
#include <stdexcept>

#include "json/parse.hpp"
#include "json/stringify.hpp"
#include "readers/reader_error.hpp"
#include "text/code_points.hpp"

namespace gn::readers {
namespace {

void validate_position(const CursorPosition& position, const std::string& label) {
	if (!std::isfinite(position.mtime_ms) || position.mtime_ms < 0) {
		throw std::invalid_argument(label + ".mtimeMs must be a non-negative finite number");
	}
	if (position.locator.empty()) throw std::invalid_argument(label + ".locator must be a non-empty string");
}

void validate_cursor_relations(const ReaderCursor& cursor) {
	if (cursor.backfill && compare_cursor_positions(*cursor.backfill, cursor) > 0) {
		throw std::invalid_argument("cursor.backfill cannot be newer than the high-water mark");
	}
	if (!cursor.catch_up) return;
	if (compare_cursor_positions(cursor.catch_up->target, cursor) <= 0) {
		throw std::invalid_argument("cursor.catchUp.target must be newer than the high-water mark");
	}
	if (compare_cursor_positions(cursor.catch_up->before, cursor) <= 0 ||
		compare_cursor_positions(cursor.catch_up->before, cursor.catch_up->target) > 0) {
		throw std::invalid_argument("cursor.catchUp.before must be within the pending catch-up range");
	}
}

void validate_cursor(const ReaderCursor& cursor) {
	validate_position(cursor, "cursor");
	if (cursor.backfill) validate_position(*cursor.backfill, "cursor.backfill");
	if (cursor.catch_up) {
		validate_position(cursor.catch_up->target, "cursor.catchUp.target");
		validate_position(cursor.catch_up->before, "cursor.catchUp.before");
	}
	validate_cursor_relations(cursor);
}

json::Value position_json(const CursorPosition& position) {
	auto value = json::Value::object();
	value.set("mtimeMs", position.mtime_ms);
	value.set("locator", position.locator);
	return value;
}

//JS の isRecord (null でも配列でもないオブジェクト)
bool is_record(const json::Value* value) { return value != nullptr && value->is_object(); }

CursorPosition parse_position(const std::string& source, const json::Value& record, const std::string& label) {
	const auto* mtime = record.find("mtimeMs");
	const auto* locator = record.find("locator");
	try {
		if (mtime == nullptr || !mtime->is_number()) throw std::invalid_argument(label + ".mtimeMs must be a non-negative finite number");
		if (locator == nullptr || !locator->is_string()) throw std::invalid_argument(label + ".locator must be a non-empty string");
		CursorPosition position{ mtime->as_number(), locator->as_string() };
		validate_position(position, label);
		return position;
	} catch (const std::invalid_argument& error) {
		throw SourceReaderError(source, label + " has an invalid position", { .cause_message = error.what() });
	}
}

}

int compare_cursor_positions(const CursorPosition& left, const CursorPosition& right) {
	if (left.mtime_ms != right.mtime_ms) return left.mtime_ms < right.mtime_ms ? -1 : 1;
	return text::js_compare(left.locator, right.locator);
}

CursorPosition position_from_descriptor(const SourceDocumentDescriptor& descriptor) {
	return { descriptor.mtime_ms, descriptor.locator };
}

ReaderCursor cursor_from_position(const CursorPosition& position) {
	ReaderCursor cursor;
	static_cast<CursorPosition&>(cursor) = position;
	return cursor;
}

std::string serialize_reader_cursor(const ReaderCursor& cursor) {
	validate_cursor(cursor);
	auto value = position_json(cursor);
	if (cursor.backfill) value.set("backfill", position_json(*cursor.backfill));
	if (cursor.catch_up) {
		auto catch_up = json::Value::object();
		catch_up.set("target", position_json(cursor.catch_up->target));
		catch_up.set("before", position_json(cursor.catch_up->before));
		value.set("catchUp", std::move(catch_up));
	}
	return json::stringify(value);
}

std::optional<ReaderCursor> parse_reader_cursor(const std::string& source, const std::optional<std::string>& serialized) {
	if (!serialized) return std::nullopt;
	json::Value value;
	try {
		value = json::parse(*serialized);
	} catch (const json::ParseError& error) {
		throw SourceReaderError(source, "cursor is not valid JSON", { .cause_message = error.what() });
	}
	if (!value.is_object()) throw SourceReaderError(source, "cursor must be a JSON object");

	ReaderCursor cursor = cursor_from_position(parse_position(source, value, "cursor"));
	if (const auto* backfill = value.find("backfill")) {
		if (!backfill->is_object()) throw SourceReaderError(source, "cursor.backfill must be an object");
		cursor.backfill = parse_position(source, *backfill, "cursor.backfill");
	}
	if (const auto* catch_up = value.find("catchUp")) {
		const auto* target = catch_up->find("target");
		const auto* before = catch_up->find("before");
		if (!catch_up->is_object() || !is_record(target) || !is_record(before)) {
			throw SourceReaderError(source, "cursor.catchUp must contain target and before positions");
		}
		cursor.catch_up = CatchUp{
			parse_position(source, *target, "cursor.catchUp.target"),
			parse_position(source, *before, "cursor.catchUp.before"),
		};
	}
	assert_cursor_for_source(source, cursor);
	return cursor;
}

void assert_cursor_for_source(const std::string& source, const std::optional<ReaderCursor>& cursor) {
	if (!cursor) return;
	try {
		validate_cursor(*cursor);
	} catch (const std::invalid_argument& error) {
		throw SourceReaderError(source, "cursor is invalid", { .cause_message = error.what() });
	}
}

}
