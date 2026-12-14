#include "ingest/failure_classification.hpp"

#include <cstddef>
#include <cstdint>
#include <system_error>
#include <typeinfo>
#include <vector>

#if defined(__GNUC__) || defined(__clang__)
#include <cstdlib>
#include <cxxabi.h>
#endif

#include "distill/distill_errors.hpp"
#include "distill/schema_issue.hpp"
#include "domain/validation_error.hpp"
#include "embedding/types.hpp"
#include "readers/reader_error.hpp"
#include "text/code_points.hpp"
#include "text/js_string.hpp"

namespace gn::ingest {
namespace {

//UTF-16 の符号単位 (TS 版の message.length と同じ数え方)
constexpr std::size_t MAX_MESSAGE_LENGTH = 300;
constexpr int MAX_CAUSE_DEPTH = 3;

//型の名前 (GCC / Clang は demangle、MSVC は "class " / "struct " を落とす)。名前は型だけで決まり、文書の内容を含まない
std::string type_name(const std::type_info& type) {
#if defined(__GNUC__) || defined(__clang__)
	int status = 0;
	char* demangled = abi::__cxa_demangle(type.name(), nullptr, nullptr, &status);
	if (status == 0 && demangled != nullptr) {
		std::string name(demangled);
		std::free(demangled);
		return name;
	}
	std::free(demangled);
	return type.name();
#else
	std::string name(type.name());
	for (const std::string_view prefix : { std::string_view("class "), std::string_view("struct ") }) {
		if (name.starts_with(prefix)) return name.substr(prefix.size());
	}
	return name;
#endif
}

//入れ子の例外 (std::throw_with_nested) の型の名前を外側から MAX_CAUSE_DEPTH 段まで
std::vector<std::string> cause_chain_names(const std::exception& error) {
	std::vector<std::string> names;
	const auto* nested = dynamic_cast<const std::nested_exception*>(&error);
	for (int depth = 0; depth < MAX_CAUSE_DEPTH && nested != nullptr && nested->nested_ptr(); ++depth) {
		try {
			std::rethrow_exception(nested->nested_ptr());
		} catch (const std::exception& cause) {
			names.push_back(type_name(typeid(cause)));
			nested = dynamic_cast<const std::nested_exception*>(&cause);
		} catch (...) {
			names.emplace_back("unknown");
			nested = nullptr;
		}
	}
	return names;
}

std::string truncate(const std::string& message) {
	if (text::utf16_length(message) <= MAX_MESSAGE_LENGTH) return message;
	return text::js_slice_utf16(message, MAX_MESSAGE_LENGTH) + "…";
}

std::string sanitize(std::string_view message) { return truncate(redact_paths(message)); }

//文面を転記せずに診断できる要約
std::string describe_unknown_error(const std::exception& error) {
	std::string summary = type_name(typeid(error));
	if (const auto* system = dynamic_cast<const std::system_error*>(&error)) {
		summary += " code=" + std::string(system->code().category().name()) + ":" + std::to_string(system->code().value());
	}
	const std::vector<std::string> causes = cause_chain_names(error);
	if (!causes.empty()) {
		summary += " cause=";
		for (std::size_t i = 0; i < causes.size(); ++i) summary += (i > 0 ? "<-" : "") + causes[i];
	}
	return truncate(summary);
}

bool is_ascii_letter(char c) { return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z'); }
bool is_word(char c) { return is_ascii_letter(c) || (c >= '0' && c <= '9') || c == '_'; }
//[\w.\-+@]
bool is_segment_char(char c) { return is_word(c) || c == '.' || c == '-' || c == '+' || c == '@'; }

//  /[A-Za-z]:[\\/][^\s"'<>|]*/ が s[i] から一致すれば終わりの位置
std::size_t windows_path_end(std::string_view s, std::size_t i) {
	if (i + 2 >= s.size() || !is_ascii_letter(s[i]) || s[i + 1] != ':' || (s[i + 2] != '\\' && s[i + 2] != '/')) return i;
	std::size_t j = i + 3;
	while (j < s.size()) {
		const char c = s[j];
		if (c == '"' || c == '\'' || c == '<' || c == '>' || c == '|') break;
		const text::CodePoint cp = text::next_code_point(s, j);
		if (text::is_js_space(cp.value)) break;
		j += cp.length;
	}
	return j;
}

//  /(?<![\w.~])\/(?:[\w.\-+@]+\/)+[\w.\-+@]*/ が s[i] から一致すれば終わりの位置
std::size_t posix_path_end(std::string_view s, std::size_t i) {
	if (s[i] != '/') return i;
	if (i > 0 && (is_word(s[i - 1]) || s[i - 1] == '.' || s[i - 1] == '~')) return i;
	std::size_t j = i + 1;
	bool has_directory = false;
	std::size_t k = j;
	while (true) {
		k = j;
		while (k < s.size() && is_segment_char(s[k])) ++k;
		if (k > j && k < s.size() && s[k] == '/') {
			j = k + 1;
			has_directory = true;
			continue;
		}
		break;
	}
	return has_directory ? k : i;
}

std::string to_basename_hint(std::string_view match) {
	std::string_view basename;
	std::size_t start = 0;
	while (start <= match.size()) {
		std::size_t end = match.find_first_of("\\/", start);
		if (end == std::string_view::npos) end = match.size();
		if (end > start) basename = match.substr(start, end - start);
		start = end + 1;
	}
	return basename.empty() || basename.find(':') != std::string_view::npos ? std::string("…") : "…/" + std::string(basename);
}

//正規表現の replace(/.../g) と同じく左から重ならずに置き換える
template <class End>
std::string replace_all(std::string_view s, End path_end) {
	std::string out;
	std::size_t i = 0;
	while (i < s.size()) {
		const std::size_t end = path_end(s, i);
		if (end > i) {
			out += to_basename_hint(s.substr(i, end - i));
			i = end;
		} else {
			out += s[i];
			++i;
		}
	}
	return out;
}

}

std::string redact_paths(std::string_view text) {
	const std::string windows = replace_all(text, windows_path_end);
	return replace_all(windows, posix_path_end);
}

ClassifiedIngestError classify_ingest_error(std::exception_ptr error) {
	try {
		std::rethrow_exception(error);
	} catch (const readers::SourceReaderError& e) {
		return { std::string(SOURCE_READ_FAILED), sanitize(e.what()) };
	} catch (const embedding::EmbeddingError& e) {
		return { std::string(EMBEDDING_FAILED), sanitize(e.what()) };
	} catch (const distill::DistillationOutputError& e) {
		return { std::string(DISTILLATION_OUTPUT_INVALID), sanitize(e.what()) };
	} catch (const distill::DistillationBackendError& e) {
		return { std::string(PROCESSING_FAILED), sanitize(e.what()) };
	} catch (const distill::SchemaError& e) {
		//TS 版の ZodError に当たる (LLM の出力・カードの検証の失敗)。文面には値が入り得るので転記しない
		return { std::string(DISTILLATION_OUTPUT_INVALID), describe_unknown_error(e) };
	} catch (const domain::ValidationError& e) {
		return { std::string(DISTILLATION_OUTPUT_INVALID), describe_unknown_error(e) };
	} catch (const std::exception& e) {
		return { std::string(PROCESSING_FAILED), describe_unknown_error(e) };
	} catch (...) {
		return { std::string(PROCESSING_FAILED), "unknown exception" };
	}
}

}
