// Domain: source-readers
#include "readers/memoria_reader.hpp"

#include <cmath>
#include <exception>
#include <set>
#include <stdexcept>
#include <string_view>

#include "config/loopback_url.hpp"
#include "json/parse.hpp"
#include "net/response_json.hpp"
#include "json/stringify.hpp"
#include "log/warning_sink.hpp"
#include "readers/batch.hpp"
#include "readers/reader_error.hpp"
#include "text/ascii_integer.hpp"
#include "text/js_date.hpp"
#include "text/js_number.hpp"
#include "text/js_string.hpp"
#include "text/js_uri.hpp"

namespace gn::readers {
namespace {

constexpr int PAGE_SIZE = 200;
constexpr int MAX_API_PAGES = 10000;
constexpr std::int64_t DEFAULT_TIMEOUT_MS = 30000;
constexpr const char* DEFAULT_DIARY_HISTORY_START_MONTH = "1970-01";
constexpr std::int64_t MAX_SAFE_INTEGER = 9007199254740991LL;
//new Date(ms) が有効な範囲 (ECMAScript の時刻値の上限)。外れれば getTime() は NaN
constexpr double MAX_TIME_VALUE = 8.64e15;
const std::string SOURCE = "memoria";

bool is_digit(char c) { return c >= '0' && c <= '9'; }

//  /^\d{4}-(?:0[1-9]|1[0-2])$/
bool is_month(const std::string& value) {
	if (value.size() != 7 || value[4] != '-') return false;
	for (std::size_t i = 0; i < 4; ++i) if (!is_digit(value[i])) return false;
	if (value[5] == '0') return value[6] >= '1' && value[6] <= '9';
	if (value[5] == '1') return value[6] >= '0' && value[6] <= '2';
	return false;
}

std::string require_month(const std::string& value, const std::string& label) {
	if (!is_month(value)) throw std::invalid_argument(label + " must use YYYY-MM");
	return value;
}

//  /^\d{4}-\d{2}-\d{2}$/
bool is_iso_date(const std::string& value) {
	if (value.size() != 10) return false;
	for (std::size_t i = 0; i < value.size(); ++i) {
		const bool dash = i == 4 || i == 7;
		if (dash ? value[i] != '-' : !is_digit(value[i])) return false;
	}
	return true;
}

std::string pad(long long value, std::size_t width) {
	std::string text = std::to_string(value);
	if (text.size() < width) text.insert(0, width - text.size(), '0');
	return text;
}

std::string month_from_epoch_ms(std::int64_t epoch_ms, const std::string& label) {
	const auto ms = static_cast<double>(epoch_ms);
	if (std::fabs(ms) > MAX_TIME_VALUE) throw std::invalid_argument(label + " must be valid");
	const auto local = text::local_year_month(ms);
	if (local.year < 0 || local.year > 9999) {
		throw std::invalid_argument(label + " year must be from 0000 through 9999");
	}
	return pad(local.year, 4) + "-" + pad(local.month, 2);
}

//require_month で YYYY-MM と確かめた後の値だけを受ける
long long month_index(const std::string& value) {
	const std::string_view month_text = value;
	const auto year = text::parse_ascii_integer<long long>(month_text.substr(0, 4));
	const auto month = text::parse_ascii_integer<long long>(month_text.substr(5, 2));
	if (!year || !month) throw std::invalid_argument("month must be YYYY-MM: " + value);
	return *year * 12 + *month - 1;
}

std::vector<std::string> enumerate_months(const std::string& start, const std::string& end) {
	const long long start_index = month_index(require_month(start, "Memoria diary history start month"));
	const long long end_index = month_index(require_month(end, "Memoria diary history end month"));
	if (start_index > end_index) {
		throw SourceReaderError(SOURCE, "Memoria diary history start " + start + " is after current month " + end);
	}
	std::vector<std::string> months;
	for (long long index = start_index; index <= end_index; ++index) {
		months.push_back(pad(index / 12, 4) + "-" + pad(index % 12 + 1, 2));
	}
	return months;
}

//value が無ければ fallback_date を読む。number (0 以上) か Date.parse できる文字列だけを受ける
double timestamp_from_value(const json::Value* value, const std::optional<std::string>& fallback_date = std::nullopt) {
	std::optional<std::string> text;
	if (value != nullptr) {
		if (value->is_number()) {
			const double number = value->as_number();
			if (std::isfinite(number) && number >= 0) return number;
		} else if (value->is_string()) {
			text = value->as_string();
		}
	} else {
		text = fallback_date;
	}
	if (text) {
		//日付だけ (UTF-16 で 10 単位) なら UTC の 0 時にする
		const std::string input = text::utf16_length(*text) == 10 ? *text + "T00:00:00.000Z" : *text;
		const auto parsed = text::js_date_parse(input);
		if (parsed && std::isfinite(*parsed) && *parsed >= 0) return *parsed;
	}
	throw SourceReaderError(SOURCE, "Memoria resource has no valid update timestamp");
}

//record.updated_at ?? record.created_at ?? fallback_date (?? は「無いか null なら次」)
double timestamp_from_record(const json::Value& record, const std::optional<std::string>& fallback_date = std::nullopt) {
	for (const char* key : {"updated_at", "created_at"}) {
		const json::Value* candidate = record.find(key);
		if (candidate != nullptr && !candidate->is_null()) return timestamp_from_value(candidate);
	}
	return timestamp_from_value(nullptr, fallback_date);
}

//Memoria の /api/tabula/pages/:id が受ける id の形 (server/tabula/reader.ts の /^[a-zA-Z0-9_-]{1,100}$/)
bool is_tabula_page_id(const std::string& id) {
	if (id.empty() || id.size() > 100) return false;
	for (const char c : id) {
		const bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-';
		if (!ok) return false;
	}
	return true;
}

//String(value).trim() が空でない string か number だけを id として受ける
std::string require_resource_id(const json::Value* value, const std::string& label) {
	std::string text;
	if (value != nullptr && value->is_string()) {
		text = text::js_trim(value->as_string());
	} else if (value != nullptr && value->is_number()) {
		text = text::js_trim(text::js_number_to_string(value->as_number()));
	} else {
		throw SourceReaderError(SOURCE, label + " has no valid id");
	}
	if (text.empty()) throw SourceReaderError(SOURCE, label + " has no valid id");
	return text;
}

const json::Value& require_record(const json::Value& value, const std::string& label) {
	if (!value.is_object()) throw SourceReaderError(SOURCE, label + " must be an object");
	return value;
}

//  /^\/api\/diary\/[^/?#]+$/ か /^\/api\/tabula\/pages\/[a-zA-Z0-9_-]{1,100}$/
bool is_allowed_detail_endpoint(const std::string& endpoint) {
	const std::string diary = "/api/diary/";
	if (endpoint.size() > diary.size() && endpoint.starts_with(diary)) {
		return endpoint.find_first_of("/?#", diary.size()) == std::string::npos;
	}
	const std::string tabula = "/api/tabula/pages/";
	return endpoint.starts_with(tabula) && is_tabula_page_id(endpoint.substr(tabula.size()));
}

std::string document_title(const json::Value& payload, const std::string& locator) {
	//Tabula の詳細は { document: { html, ... } } で、題は document の中にある
	std::vector<const json::Value*> records{ &payload };
	const json::Value* nested = payload.find("document");
	if (nested != nullptr && nested->is_object()) records.push_back(nested);
	for (const json::Value* record : records) {
		for (const char* key : {"title", "summary", "date"}) {
			const json::Value* value = record->find(key);
			if (value != nullptr && value->is_string()) {
				std::string trimmed = text::js_trim(value->as_string());
				if (!trimmed.empty()) return trimmed;
			}
		}
	}
	return locator;
}

//Number.isSafeInteger(value)
bool is_safe_integer(const json::Value& value) {
	if (!value.is_number()) return false;
	const double number = value.as_number();
	return std::isfinite(number) && std::trunc(number) == number && std::fabs(number) <= static_cast<double>(MAX_SAFE_INTEGER);
}

}

MemoriaReader::MemoriaReader(const std::string& base_url, MemoriaFetch fetch, MemoriaReaderOptions options)
	: base_url_(config::normalize_loopback_http_url(base_url, "Memoria baseUrl")),
	  fetch_(net::or_default(std::move(fetch))),
	  now_(options.now ? std::move(options.now) : clock::Clock(&clock::now_ms)),
	  warn_(options.warning_sink ? std::move(options.warning_sink) : log::stderr_warning_sink()) {
	const std::int64_t timeout_ms = options.timeout_ms.value_or(DEFAULT_TIMEOUT_MS);
	if (timeout_ms <= 0 || timeout_ms > MAX_SAFE_INTEGER) {
		throw std::invalid_argument("Memoria timeoutMs must be a positive integer");
	}
	timeout_ms_ = net::clamp_timeout_ms(timeout_ms);
	diary_history_start_month_ = require_month(
		options.diary_history_start_month.value_or(DEFAULT_DIARY_HISTORY_START_MONTH), "Memoria diaryHistoryStartMonth");
}

SourceDocumentBatch MemoriaReader::list_documents(const std::optional<ReaderCursor>& cursor, const ListDocumentsOptions&) {
	listed_payloads_.clear();
	std::vector<SourceDocumentDescriptor> descriptors = list_diary_descriptors();
	for (auto more : {list_note_descriptors(), list_task_descriptors()}) {
		descriptors.insert(descriptors.end(), std::make_move_iterator(more.begin()), std::make_move_iterator(more.end()));
	}
	std::set<std::string> seen;
	for (const auto& descriptor : descriptors) {
		if (!seen.insert(descriptor.locator).second) {
			throw SourceReaderError(SOURCE, "Memoria returned a duplicate resource: " + descriptor.locator,
				{.locator = descriptor.locator});
		}
	}
	return create_tier_one_batch(source_, std::move(descriptors), cursor);
}

SourceDocument MemoriaReader::read_document(const SourceDocumentDescriptor& descriptor) {
	assert_descriptor(descriptor);
	if (!descriptor.native_id) {
		throw SourceReaderError(SOURCE, "descriptor has an invalid Memoria endpoint", {.locator = descriptor.locator});
	}
	const std::string& endpoint = *descriptor.native_id;
	json::Value payload;
	if (endpoint.starts_with("cache:")) {
		payload = read_cached_payload(endpoint, descriptor.locator);
	} else {
		if (!is_allowed_detail_endpoint(endpoint)) {
			throw SourceReaderError(SOURCE, "descriptor has an invalid Memoria endpoint", {.locator = descriptor.locator});
		}
		payload = get_json(endpoint);
	}
	if (!payload.is_object()) {
		throw SourceReaderError(SOURCE, "Memoria detail response must be an object", {.locator = descriptor.locator});
	}
	SourceDocument document;
	document.descriptor = descriptor;
	document.source_ref = source_ref_for(descriptor);
	document.title = document_title(payload, descriptor.locator);
	document.content = json::stringify(payload, 2);
	document.metadata.set("resource", descriptor.locator.substr(0, descriptor.locator.find('/')));
	return document;
}

std::vector<SourceDocumentDescriptor> MemoriaReader::list_diary_descriptors() {
	const std::string current_month = month_from_epoch_ms(now_(), "Memoria current date");
	const auto months = enumerate_months(diary_history_start_month_, current_month);
	std::vector<SourceDocumentDescriptor> descriptors;

	//Memoria は月ごとの日記の一覧しか持たず、更新の索引が無い。古い日記の後からの編集に気づくには
	//表せる全部の月を回るしかない。変わっていない文書を読み直さないのは create_tier_one_batch が受け持つ
	for (const auto& month : months) {
		const json::Value payload = get_json("/api/diary?month=" + month);
		if (!payload.is_object()) {
			throw SourceReaderError(SOURCE, "Memoria diary response for " + month + " must be an object");
		}
		const json::Value* payload_month = payload.find("month");
		if (payload_month == nullptr || !payload_month->is_string() || payload_month->as_string() != month) {
			throw SourceReaderError(SOURCE, "Memoria diary response month mismatch for " + month);
		}
		const json::Value* items = payload.find("items");
		if (items == nullptr || !items->is_array()) {
			throw SourceReaderError(SOURCE, "Memoria diary response for " + month + " must contain an items array");
		}
		const auto& list = items->as_array();
		for (std::size_t index = 0; index < list.size(); ++index) {
			const std::string label = "diary item " + std::to_string(index) + " for " + month;
			const json::Value& record = require_record(list[index], label);
			const std::string date = require_resource_id(record.find("date"), label);
			if (!is_iso_date(date) || !date.starts_with(month + "-")) {
				throw SourceReaderError(SOURCE, label + " has an invalid date");
			}
			SourceDocumentDescriptor descriptor;
			descriptor.source = source_;
			descriptor.tier = tier();
			descriptor.locator = "diary/" + date;
			descriptor.mtime_ms = timestamp_from_record(record, date);
			descriptor.native_id = "/api/diary/" + text::js_encode_uri_component(date);
			descriptors.push_back(std::move(descriptor));
		}
	}
	return descriptors;
}

//notes は Memoria から Tabula へ移った (Memoria は /api/notes に 410 を返す)。/api/tabula/pages は Tabula への読み取りの中継で、
//Tabula が local モードならこの端末の本人のメモだけ、shared なら他の人の共有記事も返す。他人の文章を本人の判断として
//蒸留しないよう local のときだけ読み、それ以外は理由を 1 行出して飛ばす (無言にはしない)
std::vector<SourceDocumentDescriptor> MemoriaReader::list_note_descriptors() {
	const json::Value config = get_json("/api/tabula");
	const json::Value* mode = config.is_object() ? config.find("mode") : nullptr;
	if (mode == nullptr || !mode->is_string()) throw SourceReaderError(SOURCE, "Memoria tabula response must contain a mode");
	if (mode->as_string() != "local") {
		warn_("[memoria] notes are skipped: Memoria's Tabula is in \"" + mode->as_string()
			+ "\" mode, which can return other people's shared pages (only \"local\" is read)");
		return {};
	}

	std::vector<SourceDocumentDescriptor> descriptors;
	std::set<std::string> seen_ids;
	double offset = 0;
	for (int page = 0; page < MAX_API_PAGES; ++page) {
		const json::Value payload = get_json("/api/tabula/pages?offset=" + text::js_number_to_string(offset));
		const json::Value* items = payload.is_object() ? payload.find("items") : nullptr;
		if (items == nullptr || !items->is_array()) {
			throw SourceReaderError(SOURCE, "Memoria tabula pages response must contain an items array");
		}
		const auto& list = items->as_array();
		for (std::size_t index = 0; index < list.size(); ++index) {
			const std::string label = "tabula page " + std::to_string(index);
			const json::Value& item = require_record(list[index], label);
			const std::string id = require_resource_id(item.find("id"), label);
			if (!is_tabula_page_id(id)) throw SourceReaderError(SOURCE, label + " has an invalid id");
			if (!seen_ids.insert(id).second) throw SourceReaderError(SOURCE, "Memoria tabula pagination repeated id " + id);
			SourceDocumentDescriptor descriptor;
			descriptor.source = source_;
			descriptor.tier = tier();
			descriptor.locator = "notes/" + id;
			descriptor.mtime_ms = timestamp_from_value(item.find("updatedAt"));
			descriptor.native_id = "/api/tabula/pages/" + id;
			descriptors.push_back(std::move(descriptor));
		}
		const json::Value* next = payload.find("nextOffset");
		if (next == nullptr || next->is_null()) return descriptors;
		if (!is_safe_integer(*next) || next->as_number() <= offset) {
			throw SourceReaderError(SOURCE, "Memoria tabula pages response has an invalid nextOffset");
		}
		offset = next->as_number();
	}
	throw SourceReaderError(SOURCE, "Memoria tabula pagination exceeded " + std::to_string(MAX_API_PAGES) + " pages");
}

std::vector<SourceDocumentDescriptor> MemoriaReader::list_task_descriptors() {
	std::vector<SourceDocumentDescriptor> descriptors;
	std::set<std::string> seen_ids;
	std::size_t offset = 0;

	for (int page = 0; page < MAX_API_PAGES; ++page) {
		const json::Value payload = get_json("/api/tasks?limit=" + std::to_string(PAGE_SIZE) + "&offset=" + std::to_string(offset) + "&kind=all");
		const json::Value* items = payload.is_object() ? payload.find("items") : nullptr;
		if (items == nullptr || !items->is_array()) {
			throw SourceReaderError(SOURCE, "Memoria tasks response must contain an items array");
		}
		const auto& list = items->as_array();
		for (std::size_t index = 0; index < list.size(); ++index) {
			const std::string label = "tasks item " + std::to_string(index);
			const json::Value& item = require_record(list[index], label);
			const std::string id = require_resource_id(item.find("id"), label);
			if (!seen_ids.insert(id).second) {
				throw SourceReaderError(SOURCE, "Memoria tasks pagination repeated id " + id);
			}
			const std::string locator = "tasks/" + text::js_encode_uri_component(id);
			const std::string native_id = "cache:" + locator;
			listed_payloads_[native_id] = item;
			SourceDocumentDescriptor descriptor;
			descriptor.source = source_;
			descriptor.tier = tier();
			descriptor.locator = locator;
			descriptor.mtime_ms = timestamp_from_record(item);
			descriptor.native_id = native_id;
			descriptors.push_back(std::move(descriptor));
		}

		offset += list.size();
		const json::Value* total = payload.find("total");
		if (total != nullptr && total->is_number() && std::isfinite(total->as_number())
			&& static_cast<double>(offset) >= total->as_number()) {
			return descriptors;
		}
		if (list.size() < static_cast<std::size_t>(PAGE_SIZE)) return descriptors;
	}

	throw SourceReaderError(SOURCE, "Memoria tasks pagination exceeded " + std::to_string(MAX_API_PAGES) + " pages");
}

json::Value MemoriaReader::get_json(const std::string& endpoint) {
	portus::FetchRequest request;
	request.method = "GET";
	request.headers.push_back({"accept", "application/json"});
	request.timeout_ms = timeout_ms_;
	//return_redirects は既定の false: 3xx は FetchError になり、Node 版の redirect: "error" と同じく GET failed になる
	portus::FetchResponse response;
	try {
		response = fetch_(base_url_ + endpoint, request);
	} catch (const std::exception& error) {
		throw SourceReaderError(SOURCE, "Memoria GET failed: " + endpoint, {.cause_message = error.what()});
	}
	if (!response.ok()) {
		throw SourceReaderError(SOURCE, "Memoria GET " + endpoint + " returned HTTP " + std::to_string(response.status));
	}
	try {
		return net::parse_response_json(response.body);
	} catch (const json::ParseError& error) {
		throw SourceReaderError(SOURCE, "Memoria GET " + endpoint + " returned malformed JSON", {.cause_message = error.what()});
	}
}

const json::Value& MemoriaReader::read_cached_payload(const std::string& cache_key, const std::string& locator) const {
	const auto found = listed_payloads_.find(cache_key);
	if (found == listed_payloads_.end()) {
		throw SourceReaderError(SOURCE, "Memoria task descriptor must be read by the reader instance that listed it",
			{.locator = locator});
	}
	return found->second;
}

void MemoriaReader::assert_descriptor(const SourceDocumentDescriptor& descriptor) const {
	if (descriptor.source != source_ || descriptor.tier != tier()) {
		throw SourceReaderError(SOURCE, "descriptor belongs to another reader", {.locator = descriptor.locator});
	}
}

}
