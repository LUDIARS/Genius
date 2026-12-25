// Domain: distillation
#include "distill/json_completion.hpp"

#include <set>

#include "json/parse.hpp"
#include "json/stringify.hpp"
#include "json/v8_parse_error.hpp"
#include "text/code_points.hpp"
#include "text/js_string.hpp"

namespace gn::distill::detail {
namespace {

constexpr std::size_t MAX_ZOD_ISSUES = 5;

//正規表現の \s (WhiteSpace と LineTerminator) を飛ばす
std::size_t skip_js_whitespace(const std::string& text, std::size_t at) {
	while (at < text.size()) {
		const auto cp = text::next_code_point(text, at);
		if (!text::is_js_space(cp.value)) break;
		at += cp.length;
	}
	return at;
}

bool ascii_iequals(std::string_view text, std::string_view lower) {
	if (text.size() != lower.size()) return false;
	for (std::size_t i = 0; i < text.size(); ++i) {
		char c = text[i];
		if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
		if (c != lower[i]) return false;
	}
	return true;
}

//  /```(?:json)?\s*([\s\S]*?)\s*```/i の 1 番目の組 (\s は JS の空白、i は ASCII だけに効く)。合わなければ std::nullopt
std::optional<std::string> fenced_block(const std::string& text) {
	for (std::size_t open = text.find("```"); open != std::string::npos; open = text.find("```", open + 1)) {
		const std::size_t after_ticks = open + 3;
		//(?:json)? は欲張り: まず "json" を食べて試し、合わなければ食べずに試す
		for (const bool with_json : {true, false}) {
			std::size_t start = after_ticks;
			if (with_json) {
				if (!ascii_iequals(std::string_view(text).substr(start, 4), "json")) continue;
				start += 4;
			}
			start = skip_js_whitespace(text, start);
			//最短の中身: start から順に「空白の後に ```」が来る最初の位置で切る
			for (std::size_t end = start; end <= text.size();) {
				const std::size_t close = skip_js_whitespace(text, end);
				if (text.compare(close, 3, "```") == 0) return text.substr(start, end - start);
				if (end == text.size()) break;
				//空白の並びの途中から始めても同じ close に着くので、並びごと飛ばす (長い空白で 2 乗の手間にしない)
				end = close > end ? close : end + text::next_code_point(text, end).length;
			}
		}
	}
	return std::nullopt;
}

//最初の open から括弧の対が閉じるまで。JSON の文字列の中の括弧と escape は数えない。閉じなければ std::nullopt
std::optional<std::string> balanced_slice(const std::string& text, char open, char close) {
	const auto start = text.find(open);
	if (start == std::string::npos) return std::nullopt;
	int depth = 0;
	bool in_string = false;
	bool escaped = false;
	for (std::size_t index = start; index < text.size(); ++index) {
		const char c = text[index];
		if (in_string) {
			if (escaped) escaped = false;
			else if (c == '\\') escaped = true;
			else if (c == '"') in_string = false;
			continue;
		}
		if (c == '"') in_string = true;
		else if (c == open) depth += 1;
		else if (c == close) {
			depth -= 1;
			if (depth == 0) return text.substr(start, index - start + 1);
		}
	}
	return std::nullopt;
}

//モデルは囲みの前後に説明を付けることがある (2026-07-31 の channel-archives 482 件の失敗の実際の原因)。
//括弧は { 起点と [ 起点を別々に試す (説明に「以下 [参考] の通り」のような括弧があると、最初の括弧が JSON の始まりとは限らない)。
//対で切るのは、JSON の後ろの説明に括弧があると「最後の }」では説明まで巻き込むから
std::vector<std::string> json_candidates(const std::string& raw) {
	const std::string trimmed = text::js_trim(raw);
	std::vector<std::string> candidates{ trimmed };
	if (auto fence = fenced_block(trimmed); fence && !fence->empty()) candidates.push_back(*fence);
	for (const auto& [open, close] : { std::pair{ '{', '}' }, std::pair{ '[', ']' } }) {
		if (auto balanced = balanced_slice(trimmed, open, close)) candidates.push_back(*balanced);
	}
	return candidates;
}

std::string join_path(const std::vector<std::string>& path) {
	std::string joined;
	for (std::size_t i = 0; i < path.size(); ++i) {
		if (i > 0) joined += '.';
		joined += path[i];
	}
	return joined.empty() ? "(root)" : joined;
}

//  "cards.3.category" → "cards[].category" (path.replace(/\.\d+(?=\.|$)/g, "[]"))
std::string generic_path(const std::string& path) {
	std::string out;
	std::size_t i = 0;
	while (i < path.size()) {
		if (path[i] == '.') {
			std::size_t j = i + 1;
			while (j < path.size() && path[j] >= '0' && path[j] <= '9') ++j;
			if (j > i + 1 && (j == path.size() || path[j] == '.')) {
				out += "[]";
				i = j;
				continue;
			}
		}
		out += path[i];
		++i;
	}
	return out;
}

}

std::variant<json::Value, std::string> parse_first_candidate(const std::string& raw) {
	std::string last_error = "SyntaxError";
	for (const auto& candidate : json_candidates(raw)) {
		try {
			return json::parse(candidate);
		} catch (const json::ParseError&) {
			const auto position = json::v8_json_error_position(candidate);
			last_error = position ? "SyntaxError(position " + std::to_string(*position) + ")" : "SyntaxError";
		}
	}
	return last_error;
}

std::string summarize_schema_error(const SchemaError& error) {
	std::string issues;
	const auto& list = error.issues();
	for (std::size_t i = 0; i < list.size() && i < MAX_ZOD_ISSUES; ++i) {
		if (i > 0) issues += ", ";
		issues += join_path(list[i].path) + ": " + list[i].code;
	}
	return "ZodError(" + issues + (list.size() > MAX_ZOD_ISSUES ? ", …" : "") + ")";
}

//2026-08-21 の review の全滅 (25/25 が category の enum 違反を 3 回続けて返した) の原因は、頼み直しが同じ要求を
//送るだけで何が違ったかを伝えていなかったこと。配列の要素ごとに同じ enum 違反が出るのが実際の形なので、
//同じ文になる指示は畳む (受け付ける値の一覧を要素の数だけ繰り返しても伝わる情報は増えない)
std::optional<std::string> correction_hint(const SchemaError& error) {
	std::vector<std::string> hints;
	std::set<std::string> seen;
	const auto& list = error.issues();
	for (std::size_t i = 0; i < list.size() && i < MAX_ZOD_ISSUES; ++i) {
		const auto& issue = list[i];
		const std::string path = join_path(issue.path);
		std::string hint;
		if (issue.code == "invalid_value") {
			std::string allowed;
			for (std::size_t k = 0; k < issue.values.size(); ++k) {
				if (k > 0) allowed += ", ";
				allowed += json::stringify(issue.values[k]);
			}
			hint = "Every " + generic_path(path) + " must be exactly one of: " + allowed + ". Do not invent a value outside this list.";
		} else {
			hint = path + ": " + issue.code;
		}
		if (seen.insert(hint).second) hints.push_back(hint);
	}
	if (hints.empty()) return std::nullopt;
	std::string joined;
	for (std::size_t i = 0; i < hints.size(); ++i) joined += (i > 0 ? " " : "") + hints[i];
	return joined;
}

DistillCompletionRequest with_correction_hint(const DistillCompletionRequest& request, const std::string& hint) {
	DistillCompletionRequest corrected = request;
	corrected.system_prompt = request.system_prompt + "\n\n" + "Your previous reply did not satisfy the required schema: " + hint +
		" Reply again with the full corrected JSON, following the rules above.";
	return corrected;
}

void throw_output_error(const std::vector<std::string>& failures) {
	std::string joined;
	for (std::size_t i = 0; i < failures.size(); ++i) joined += (i > 0 ? " | " : "") + failures[i];
	throw DistillationOutputError("Distillation returned invalid JSON after " + std::to_string(JSON_COMPLETION_MAX_RETRIES + 1) +
		" attempts: " + joined);
}

}
