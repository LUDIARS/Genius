// Domain: source-readers
//リーダの Node 版との互換 (spec/plan/cpp-port.md の W2)。
//native/tests/tools/reader-compat.ts が癖のあるファイルのディレクトリを作り、Node 版のリーダで読んだ結果を書き出す。
//C++ 版が同じディレクトリを読んで同じ形の JSON を作り、JSON.stringify(results, null, 2) の綴りまで同じかを比べる
//(descriptor の mtimeMs・並び・cursor・タイトル・本文・metadata・エラー文を全部含む)。パスは ctest の fixture が渡す:
//  GN_READER_COMPAT_DIR  … reader-compat.ts が作ったディレクトリ
//  GN_READER_COMPAT_JSON … Node 版の結果
//Memoria は <dir>/memoria-scenarios.json の応答 (endpoint → status と 16 進の body) を返す偽の fetch で両方が読む
#include <cstdlib>
#include <fstream>
#include <functional>
#include <memory>
#include <sstream>
#include <string>
#include <variant>

#include "../check.hpp"
#include "json/parse.hpp"
#include "json/stringify.hpp"
#include "readers/channel_archive_reader.hpp"
#include "readers/claude_jsonl_reader.hpp"
#include "readers/codex_jsonl_reader.hpp"
#include "readers/cursor.hpp"
#include "readers/memoria_reader.hpp"
#include "readers/memory_reader.hpp"
#include "readers/review_reader.hpp"
#include "readers/session_log_reader.hpp"

namespace {

using gn::json::Value;

std::string env(const char* name) {
	const char* value = std::getenv(name);
	if (value == nullptr || *value == '\0') throw gn::test::Failure(std::string(name) + " is not set (run this through ctest)");
	return value;
}

Value descriptor_json(const gn::readers::SourceDocumentDescriptor& descriptor) {
	auto value = Value::object();
	value.set("source", descriptor.source);
	value.set("tier", descriptor.tier);
	value.set("locator", descriptor.locator);
	value.set("mtimeMs", descriptor.mtime_ms);
	value.set("sizeBytes", descriptor.size_bytes ? Value(*descriptor.size_bytes) : Value());
	value.set("nativeId", descriptor.native_id ? Value(*descriptor.native_id) : Value());
	return value;
}

Value descriptors_json(const std::vector<gn::readers::SourceDocumentDescriptor>& descriptors) {
	Value::Array items;
	for (const auto& descriptor : descriptors) items.push_back(descriptor_json(descriptor));
	return Value(std::move(items));
}

Value cursor_json(const std::optional<gn::readers::ReaderCursor>& cursor) {
	return cursor ? Value(gn::readers::serialize_reader_cursor(*cursor)) : Value();
}

//reader-compat.ts の collect: 流し読みの本文 (途中で失敗したらそこまでとエラー文)
void collect(Value& item, const gn::readers::SourceDocumentContent& content) {
	if (const auto* text = std::get_if<std::string>(&content)) {
		item.set("content", *text);
		return;
	}
	std::string text;
	try {
		auto stream = std::get<gn::readers::ContentStreamFactory>(content)();
		while (auto chunk = stream->next()) text += *chunk;
		item.set("content", text);
	} catch (const std::exception& error) {
		item.set("content", text);
		item.set("contentError", error.what());
	}
}

//reader-compat.ts の sequence
Value sequence(gn::readers::SourceReader& reader, double budget) {
	Value::Array steps;
	std::optional<gn::readers::ReaderCursor> cursor;
	for (int i = 0; i < 30; ++i) {
		const auto batch = reader.list_documents(cursor, { budget });
		Value::Array locators;
		for (const auto& descriptor : batch.documents) locators.push_back(Value(descriptor.locator));
		auto step = Value::object();
		step.set("locators", Value(std::move(locators)));
		step.set("cursor", cursor_json(batch.next_cursor));
		steps.push_back(std::move(step));
		if (batch.documents.empty()) break;
		cursor = batch.next_cursor;
	}
	return Value(std::move(steps));
}

//reader-compat.ts の dump と同じ形
Value dump(const std::string& name, const std::function<std::unique_ptr<gn::readers::SourceReader>()>& make) {
	auto result = Value::object();
	result.set("name", name);
	try {
		const auto reader = make();
		const auto batch = reader->list_documents(std::nullopt);
		const auto again = reader->list_documents(batch.next_cursor);
		Value::Array documents;
		for (const auto& descriptor : batch.documents) {
			auto item = Value::object();
			item.set("locator", descriptor.locator);
			try {
				auto document = reader->read_document(descriptor);
				item.set("sourceRef", document.source_ref);
				item.set("title", document.title ? Value(*document.title) : Value());
				collect(item, document.content);
				item.set("metadata", std::move(document.metadata));
			} catch (const std::exception& error) {
				item.set("error", error.what());
			}
			documents.push_back(std::move(item));
		}
		result.set("list", descriptors_json(batch.documents));
		result.set("nextCursor", cursor_json(batch.next_cursor));
		result.set("again", descriptors_json(again.documents));
		result.set("againCursor", cursor_json(again.next_cursor));
		result.set("documents", Value(std::move(documents)));
		if (reader->tier() == 2) {
			result.set("budget1", sequence(*reader, 1));
			result.set("budget3", sequence(*reader, 3));
		}
	} catch (const std::exception& error) {
		result.set("error", error.what());
	}
	return result;
}

std::string read_file(const std::string& path) {
	std::ifstream file(path, std::ios::binary);
	if (!file) throw gn::test::Failure("cannot open " + path);
	std::ostringstream text;
	text << file.rdbuf();
	return text.str();
}

std::string from_hex(const std::string& hex) {
	auto digit = [](char c) { return c <= '9' ? c - '0' : c - 'a' + 10; };
	std::string bytes;
	for (std::size_t i = 0; i + 1 < hex.size(); i += 2) bytes.push_back(static_cast<char>(digit(hex[i]) * 16 + digit(hex[i + 1])));
	return bytes;
}

//reader-compat.ts の memoriaFetch: 載っていない endpoint は 404
gn::readers::MemoriaFetch memoria_fetch(const Value& responses) {
	return [&responses](const std::string& url, const portus::FetchRequest&) {
		const std::string base = "http://127.0.0.1:5180";
		portus::FetchResponse response;
		const Value* found = responses.find(url.substr(base.size()));
		if (found == nullptr) {
			response.status = 404;
			response.body = "{}";
			return response;
		}
		response.status = static_cast<int>(found->find("status")->as_number());
		response.body = from_hex(found->find("body")->as_string());
		return response;
	};
}

//違えば最初に違う行の前後を見せて失敗する
void check_same_text(const std::string& actual, const std::string& expected) {
	if (actual == expected) return;
	std::istringstream a(actual);
	std::istringstream e(expected);
	std::string line_a;
	std::string line_e;
	std::size_t number = 0;
	while (true) {
		const bool more_a = static_cast<bool>(std::getline(a, line_a));
		const bool more_e = static_cast<bool>(std::getline(e, line_e));
		++number;
		if (!more_a && !more_e) break;
		if (!more_a || !more_e || line_a != line_e) {
			throw gn::test::Failure("differs at line " + std::to_string(number) + "\n--- C++\n" + (more_a ? line_a : "<end>") +
				"\n--- Node\n" + (more_e ? line_e : "<end>"));
		}
	}
	throw gn::test::Failure("differs (line endings)");
}

}

GN_TEST("reads the same documents, cursors and errors as the Node readers") {
	const std::string root = env("GN_READER_COMPAT_DIR");
	auto path = [&](const std::string& name) { return root + "/" + name; };
	using namespace gn::readers;
	Value::Array results;
	results.push_back(dump("memory", [&] { return std::make_unique<MemoryReader>(path("memory")); }));
	results.push_back(dump("session-logs", [&] { return std::make_unique<SessionLogReader>(path("session-logs")); }));
	results.push_back(dump("channel-archives", [&] { return std::make_unique<ChannelArchiveReader>(path("channel-archives")); }));
	results.push_back(dump("review", [&] { return std::make_unique<ReviewReader>(path("review")); }));
	results.push_back(dump("review-malformed", [&] { return std::make_unique<ReviewReader>(path("review-malformed")); }));
	results.push_back(dump("review-bad-date", [&] { return std::make_unique<ReviewReader>(path("review-bad-date")); }));
	results.push_back(dump("review-bom", [&] { return std::make_unique<ReviewReader>(path("review-bom")); }));
	results.push_back(dump("claude", [&] { return std::make_unique<ClaudeJsonlReader>(path("claude")); }));
	results.push_back(dump("codex", [&] { return std::make_unique<CodexJsonlReader>(path("codex")); }));
	results.push_back(dump("missing", [&] { return std::make_unique<MemoryReader>(path("does-not-exist")); }));
	const Value scenarios = gn::json::parse(read_file(path("memoria-scenarios.json")));
	for (const auto& scenario : scenarios.as_array()) {
		//notes を飛ばした警告も Node 版と同じ文面・同じ回数か比べる
		auto warnings = std::make_shared<Value::Array>();
		Value result = dump(scenario.find("name")->as_string(), [&] {
			MemoriaReaderOptions options;
			options.diary_history_start_month = scenario.find("startMonth")->as_string();
			const auto now = static_cast<std::int64_t>(scenario.find("nowMs")->as_number());
			options.now = [now] { return now; };
			options.warning_sink = [warnings](const std::string& message) { warnings->push_back(Value(message)); };
			return std::make_unique<MemoriaReader>("http://127.0.0.1:5180", memoria_fetch(*scenario.find("responses")), options);
		});
		result.set("warnings", Value(std::move(*warnings)));
		results.push_back(std::move(result));
	}
	check_same_text(gn::json::stringify(Value(std::move(results)), 2), read_file(env("GN_READER_COMPAT_JSON")));
}

GN_TEST_MAIN()
