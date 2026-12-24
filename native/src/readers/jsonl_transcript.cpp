// Domain: source-readers
#include "readers/jsonl_transcript.hpp"

#include <memory>
#include <system_error>
#include <vector>

#include "json/parse.hpp"
#include "readers/line_reader.hpp"
#include "readers/reader_error.hpp"
#include "text/js_string.hpp"

namespace gn::readers {
namespace {

using json::Value;

//JS の a ?? b に当たる読み方: 無い・null は「無い」
const Value* present(const Value* value) { return value != nullptr && !value->is_null() ? value : nullptr; }

bool is_string_equal(const Value* value, std::string_view expected) {
	return value != nullptr && value->is_string() && value->as_string() == expected;
}

std::optional<std::string> normalize_role(const Value* value) {
	if (is_string_equal(value, "user") || is_string_equal(value, "human")) return "user";
	if (is_string_equal(value, "assistant") || is_string_equal(value, "agent")) return "assistant";
	if (is_string_equal(value, "system")) return "system";
	return std::nullopt;
}

void extract_text(const Value* value, std::vector<std::string>& parts);

void extract_text_block(const Value& value, std::vector<std::string>& parts) {
	if (value.is_string()) {
		extract_text(&value, parts);
		return;
	}
	if (!value.is_object()) return;
	const auto* type = value.find("type");
	if (is_string_equal(type, "tool_result") || is_string_equal(type, "tool_use")) return;
	if (const auto* text = value.find("text"); text != nullptr && text->is_string()) {
		extract_text(text, parts);
		return;
	}
	if (const auto* content = value.find("content"); content != nullptr && (content->is_string() || content->is_array())) {
		extract_text(content, parts);
	}
}

void extract_text(const Value* value, std::vector<std::string>& parts) {
	if (value == nullptr) return;
	if (value->is_string()) {
		std::string text = text::js_trim(value->as_string());
		if (!text.empty()) parts.push_back(std::move(text));
		return;
	}
	if (value->is_array()) {
		for (const auto& item : value->as_array()) extract_text_block(item, parts);
		return;
	}
	extract_text_block(*value, parts);
}

std::optional<std::string> format_turn(const std::string& role, const Value* content) {
	std::vector<std::string> parts;
	extract_text(content, parts);
	std::string joined;
	for (std::size_t i = 0; i < parts.size(); ++i) {
		if (i > 0) joined.push_back('\n');
		joined += parts[i];
	}
	const std::string text = text::js_trim(joined);
	if (text.empty()) return std::nullopt;
	return "[" + role + "]\n" + text + "\n";
}

class JsonlTranscriptStream : public ContentStream {
public:
	JsonlTranscriptStream(std::string source, std::string locator, std::string path, TranscriptRecordFormatter formatter)
		: source_(std::move(source)), locator_(std::move(locator)), path_(std::move(path)), formatter_(std::move(formatter)) {}

	std::optional<std::string> next() override {
		if (done_) return std::nullopt;
		try {
			if (!lines_) lines_ = std::make_unique<LineReader>(path_);
			while (auto original = lines_->next()) {
				++line_number_;
				std::string_view line = *original;
				if (line_number_ == 1 && line.substr(0, 3) == "\xEF\xBB\xBF") line.remove_prefix(3);
				if (text::js_trim(line).empty()) continue;
				Value value;
				try {
					value = json::parse(line);
				} catch (const json::ParseError& error) {
					throw SourceReaderError(source_, "malformed JSONL at line " + std::to_string(line_number_),
						{ .locator = locator_, .cause_message = error.what() });
				}
				if (!value.is_object()) {
					throw SourceReaderError(source_, "JSONL line " + std::to_string(line_number_) + " must contain an object", { .locator = locator_ });
				}
				if (auto formatted = formatter_(value)) {
					++emitted_;
					return formatted;
				}
			}
		} catch (const SourceReaderError&) {
			done_ = true;
			lines_.reset();
			throw;
		} catch (const std::system_error& error) {
			done_ = true;
			lines_.reset();
			throw SourceReaderError(source_, "cannot stream JSONL source document", { .locator = locator_, .cause = error.code() });
		}
		done_ = true;
		lines_.reset();
		if (emitted_ == 0) {
			throw SourceReaderError(source_, "JSONL transcript contains no conversational records", { .locator = locator_ });
		}
		return std::nullopt;
	}

private:
	std::string source_;
	std::string locator_;
	std::string path_;
	TranscriptRecordFormatter formatter_;
	std::unique_ptr<LineReader> lines_;
	std::size_t line_number_ = 0;
	std::size_t emitted_ = 0;
	bool done_ = false;
};

}

ContentStreamFactory create_replayable_jsonl_transcript(const std::string& source, const std::string& locator,
	const std::string& absolute_path, TranscriptRecordFormatter formatter) {
	return [=]() -> std::unique_ptr<ContentStream> {
		return std::make_unique<JsonlTranscriptStream>(source, locator, absolute_path, formatter);
	};
}

std::optional<std::string> format_claude_transcript_record(const Value& record) {
	const auto* message = record.find("message");
	const Value* message_record = message != nullptr && message->is_object() ? message : nullptr;
	//messageRecord?.role ?? record.role ?? record.type
	const Value* role_value = message_record != nullptr ? present(message_record->find("role")) : nullptr;
	if (role_value == nullptr) role_value = present(record.find("role"));
	if (role_value == nullptr) role_value = record.find("type");
	const auto role = normalize_role(role_value);
	if (!role) return std::nullopt;
	//messageRecord?.content ?? (typeof message === "string" ? message : record.content)
	const Value* content = message_record != nullptr ? present(message_record->find("content")) : nullptr;
	if (content == nullptr) content = message != nullptr && message->is_string() ? message : record.find("content");
	return format_turn(*role, content);
}

std::optional<std::string> format_codex_transcript_record(const Value& record) {
	const auto* payload_value = record.find("payload");
	const Value* payload = payload_value != nullptr && payload_value->is_object() ? payload_value : nullptr;
	const auto* type = record.find("type");
	if (is_string_equal(type, "response_item") && payload != nullptr && is_string_equal(payload->find("type"), "message")) {
		const auto role = normalize_role(payload->find("role"));
		return role ? format_turn(*role, payload->find("content")) : std::nullopt;
	}
	if (is_string_equal(type, "event_msg") && payload != nullptr) {
		const auto* payload_type = payload->find("type");
		std::optional<std::string> role;
		if (is_string_equal(payload_type, "user_message")) role = "user";
		else if (is_string_equal(payload_type, "agent_message")) role = "assistant";
		return role ? format_turn(*role, payload->find("message")) : std::nullopt;
	}
	const auto role = normalize_role(record.find("role"));
	return role ? format_turn(*role, record.find("content")) : std::nullopt;
}

}
