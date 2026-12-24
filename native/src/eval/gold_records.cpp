// Domain: cli-and-eval
//@spec トラブルシューティング) / Recall 評価
#include "eval/gold_records.hpp"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <set>
#include <string_view>

#include "api/input_reader.hpp"
#include "json/parse.hpp"
#include "text/js_string.hpp"
#include "text/utf8_decode.hpp"

namespace gn::eval {
namespace {

GoldRecord read_record(api::InputReader& reader, const json::Value& value) {
	GoldRecord record;
	const json::Value* object = reader.object(value);
	if (object == nullptr) return record;
	reader.at("query");
	record.query = reader.text(object->find("query"), std::nullopt).value_or("");
	const std::string path = "expectedSourceRefs";
	reader.at(path);
	const json::Value* refs = object->find(path);
	if (const auto* items = reader.array(refs, 1, std::nullopt)) {
		for (std::size_t i = 0; i < items->size(); ++i) {
			reader.at(path + "." + std::to_string(i));
			record.expected_source_refs.push_back(reader.text(&(*items)[i], std::nullopt).value_or(""));
		}
		reader.at(path);
		const bool items_failed = reader.failed();
		reader.check_size(*items, 1, std::nullopt);
		const std::set<std::string> unique(record.expected_source_refs.begin(), record.expected_source_refs.end());
		if (!items_failed && unique.size() != items->size()) reader.fail("expectedSourceRefs must be unique");
	}
	reader.at("");
	reader.reject_unknown_keys(*object, { "query", "expectedSourceRefs" });
	return record;
}

}

std::optional<std::vector<GoldRecord>> load_gold_records(const std::string& path) {
	const std::filesystem::path file_path(std::u8string(path.begin(), path.end()));
	std::error_code error;
	if (!std::filesystem::exists(file_path, error) && !error) return std::nullopt;
	const std::string failed = "Failed to read gold evaluation file " + path;
	if (std::filesystem::is_directory(file_path, error)) throw GoldRecordError(failed);
	std::ifstream file(file_path, std::ios::binary);
	const std::string bytes{ std::istreambuf_iterator<char>(file), {} };
	if (file.bad() || !file.is_open()) throw GoldRecordError(failed);

	const std::string contents = text::decode_utf8_lossy(bytes);
	std::vector<GoldRecord> records;
	std::size_t line_number = 0;
	for (std::size_t start = 0; start <= contents.size();) {
		const std::size_t end = std::min(contents.find('\n', start), contents.size());
		const std::string line = text::js_trim(std::string_view(contents).substr(start, end - start));
		start = end + 1;
		++line_number;
		if (line.empty()) continue;
		const std::string where = "Malformed gold JSONL at line " + std::to_string(line_number) + ": ";
		json::Value decoded;
		try {
			decoded = json::parse(line);
		} catch (const json::ParseError&) {
			throw GoldRecordError(where + "invalid JSON");
		}
		api::InputReader reader("record");
		GoldRecord record = read_record(reader, decoded);
		if (reader.failed()) throw GoldRecordError(where + reader.joined());
		records.push_back(std::move(record));
	}
	if (records.empty()) throw GoldRecordError("Malformed gold JSONL: the file contains no records");
	return records;
}

}
