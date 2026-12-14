#include "readers/memoria_reader.hpp"

#include <climits>
#include <cmath>
#include <exception>
#include <set>
#include <stdexcept>

#include "config/loopback_url.hpp"
#include "json/parse.hpp"
#include "json/stringify.hpp"
#include "readers/batch.hpp"
#include "readers/reader_error.hpp"
#include "text/js_date.hpp"
#include "text/js_number.hpp"
#include "text/js_string.hpp"
#include "text/js_uri.hpp"
#include "text/utf8_decode.hpp"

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

//正規表現で確かめた後なので年と月は数字だけ
long long month_index(const std::string& value) {
	const long long year = std::stoll(value.substr(0, 4));
	const long long month = std::stoll(value.substr(5, 2));
	return year * 12 + month - 1;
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

//record.updated_at ?? record.created_at ?? fallback_date (?? は「無いか null なら次」)
double timestamp_from_record(const json::Value& record, const std::optional<std::string>& fallback_date = std::nullopt) {
	const json::Value* value = nullptr;
	for (const char* key : {"updated_at", "created_at"}) {
		const json::Value* candidate = record.find(key);
		if (candidate != nullptr && !candidate->is_null()) {
			value = candidate;
			break;
		}
	}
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

//  /^\/api\/(?:diary|notes|tasks)\/[^/?#]+$/
bool is_allowed_detail_endpoint(const std::string& endpoint) {
	for (const char* prefix : {"/api/diary/", "/api/notes/", "/api/tasks/"}) {
		const std::string head = prefix;
		if (endpoint.size() > head.size() && endpoint.compare(0, head.size(), head) == 0) {
			return endpoint.find_first_of("/?#", head.size()) == std::string::npos;
		}
	}
	return false;
}

std::string document_title(const json::Value& payload, const std::string& locator) {
	for (const char* key : {"title", "summary", "date"}) {
		const json::Value* value = payload.find(key);
		if (value != nullptr && value->is_string()) {
			std::string trimmed = text::js_trim(value->as_string());
			if (!trimmed.empty()) return trimmed;
		}
	}
	return locator;
}

std::string strip_bom(std::string text) {
	if (text.starts_with("\xEF\xBB\xBF")) text.erase(0, 3);
	return text;
}

}

MemoriaReader::MemoriaReader(const std::string& base_url, MemoriaFetch fetch, MemoriaReaderOptions options)
	: base_url_(config::normalize_loopback_http_url(base_url, "Memoria baseUrl")),
	  fetch_(fetch ? std::move(fetch) : MemoriaFetch(&portus::fetch)),
	  now_(options.now ? std::move(options.now) : clock::Clock(&clock::now_ms)) {
	const std::int64_t timeout_ms = options.timeout_ms.value_or(DEFAULT_TIMEOUT_MS);
	if (timeout_ms <= 0 || timeout_ms > MAX_SAFE_INTEGER) {
		throw std::invalid_argument("Memoria timeoutMs must be a positive integer");
	}
	//Portus の上限は int。それより長い待ちは事実上無期限なので丸めてよい
	timeout_ms_ = timeout_ms > INT_MAX ? INT_MAX : static_cast<int>(timeout_ms);
	diary_history_start_month_ = require_month(
		options.diary_history_start_month.value_or(DEFAULT_DIARY_HISTORY_START_MONTH), "Memoria diaryHistoryStartMonth");
}

SourceDocumentBatch MemoriaReader::list_documents(const std::optional<ReaderCursor>& cursor, const ListDocumentsOptions&) {
	listed_payloads_.clear();
	std::vector<SourceDocumentDescriptor> descriptors = list_diary_descriptors();
	for (const char* resource : {"notes", "tasks"}) {
		auto more = list_paginated_descriptors(resource);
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

std::vector<SourceDocumentDescriptor> MemoriaReader::list_paginated_descriptors(const std::string& resource) {
	std::vector<SourceDocumentDescriptor> descriptors;
	std::set<std::string> seen_ids;
	std::size_t offset = 0;
	const bool tasks = resource == "tasks";

	for (int page = 0; page < MAX_API_PAGES; ++page) {
		const json::Value payload = get_json("/api/" + resource + "?limit=" + std::to_string(PAGE_SIZE)
			+ "&offset=" + std::to_string(offset) + (tasks ? "&kind=all" : ""));
		const json::Value* items = payload.is_object() ? payload.find("items") : nullptr;
		if (items == nullptr || !items->is_array()) {
			throw SourceReaderError(SOURCE, "Memoria " + resource + " response must contain an items array");
		}
		const auto& list = items->as_array();
		for (std::size_t index = 0; index < list.size(); ++index) {
			const std::string label = resource + " item " + std::to_string(index);
			const json::Value& item = require_record(list[index], label);
			const std::string id = require_resource_id(item.find("id"), label);
			if (!seen_ids.insert(id).second) {
				throw SourceReaderError(SOURCE, "Memoria " + resource + " pagination repeated id " + id);
			}
			const std::string encoded = text::js_encode_uri_component(id);
			const std::string locator = resource + "/" + encoded;
			const std::string native_id = tasks ? "cache:" + locator : "/api/" + resource + "/" + encoded;
			if (tasks) listed_payloads_[native_id] = item;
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

	throw SourceReaderError(SOURCE, "Memoria " + resource + " pagination exceeded " + std::to_string(MAX_API_PAGES) + " pages");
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
	//Response#json と同じく UTF-8 として読み、BOM を落としてから JSON.parse
	try {
		return json::parse(strip_bom(text::decode_utf8_lossy(response.body)));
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
