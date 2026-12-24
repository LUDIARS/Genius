// Domain: session-discard
#include "readers/claude_session_origin.hpp"

#include <set>
#include <vector>

#include "json/parse.hpp"
#include "readers/line_reader.hpp"

namespace gn::readers {
namespace {

using json::Value;

bool is_separator(char c) { return c == '/' || c == '\\'; }

char lower(char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; }

bool is_hex(char c) {
	const char l = lower(c);
	return (l >= '0' && l <= '9') || (l >= 'a' && l <= 'f');
}

bool equals_ignore_case(std::string_view text, std::string_view expected) {
	if (text.size() != expected.size()) return false;
	for (std::size_t i = 0; i < text.size(); ++i) {
		if (lower(text[i]) != expected[i]) return false;
	}
	return true;
}

//  /[\\/]lictor[\\/]sessions[\\/](lictor-[0-9a-f]{8}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{12})[\\/]*$/i
//  /i は u フラグ無しなので ASCII の大小だけを同一視する (ASCII 以外の文字が ASCII に畳まれることは無い)。
//  末尾に固定されていて、id は 16 進で終わるので、末尾の区切りの並びを全部落とした位置で id が終わる形だけを見ればよい
std::optional<std::string> lictor_session_id(std::string_view directory) {
	std::size_t end = directory.size();
	while (end > 0 && is_separator(directory[end - 1])) --end;
	constexpr std::size_t ID_LENGTH = 7 + 36;	//"lictor-" + uuid
	constexpr std::string_view TAIL = "lictor/sessions/";	//区切りは / か \ のどちらでもよい
	if (end < ID_LENGTH + TAIL.size() + 1) return std::nullopt;
	const std::string_view id = directory.substr(end - ID_LENGTH, ID_LENGTH);
	if (!equals_ignore_case(id.substr(0, 7), "lictor-")) return std::nullopt;
	const std::string_view uuid = id.substr(7);
	for (std::size_t i = 0; i < uuid.size(); ++i) {
		const bool dash = i == 8 || i == 13 || i == 18 || i == 23;
		if (dash ? uuid[i] != '-' : !is_hex(uuid[i])) return std::nullopt;
	}
	const std::string_view before = directory.substr(end - ID_LENGTH - TAIL.size() - 1, TAIL.size() + 1);
	if (!is_separator(before[0]) || !equals_ignore_case(before.substr(1, 6), "lictor") || !is_separator(before[7]) ||
		!equals_ignore_case(before.substr(8, 8), "sessions") || !is_separator(before[16])) {
		return std::nullopt;
	}
	std::string result(id);
	for (char& c : result) c = lower(c);
	return result;
}

//std::nullopt = environment の記録ではない行
std::optional<std::vector<std::string>> session_ids_in_line(std::string_view line) {
	if (line.find("\"environment\"") == std::string_view::npos) return std::nullopt;
	if (line.substr(0, 3) == "\xEF\xBB\xBF") line.remove_prefix(3);
	Value record;
	try {
		record = json::parse(line);
	} catch (const json::ParseError&) {
		//壊れた行は transcript 本体の流し読みが SourceReaderError で報告する。ここは id の手掛かり探しなので、
		//その行を手掛かりにしないだけにする
		return std::nullopt;
	}
	const auto* attachment = record.find("attachment");
	if (attachment == nullptr || !attachment->is_object()) return std::nullopt;
	const auto* type = attachment->find("type");
	if (type == nullptr || !type->is_string() || type->as_string() != "environment") return std::nullopt;
	const auto* snapshot = attachment->find("snapshot");
	const auto* directories = snapshot != nullptr ? snapshot->find("additionalWorkingDirectories") : nullptr;
	std::vector<std::string> ids;
	if (directories == nullptr || !directories->is_array()) return ids;
	for (const auto& directory : directories->as_array()) {
		if (!directory.is_string()) continue;
		if (auto id = lictor_session_id(directory.as_string())) ids.push_back(std::move(*id));
	}
	return ids;
}

}

std::optional<std::string> probe_claude_concordia_session_id(const std::string& absolute_path, std::size_t max_lines) {
	LineReader lines(absolute_path);
	std::set<std::string> ids;
	std::size_t line_number = 0;
	bool saw_environment = false;
	while (auto line = lines.next()) {
		++line_number;
		if (line_number > max_lines) break;
		const auto found = session_ids_in_line(*line);
		if (!found) continue;
		saw_environment = true;
		ids.insert(found->begin(), found->end());
	}
	if (!saw_environment || ids.size() != 1) return std::nullopt;
	return *ids.begin();
}

}
