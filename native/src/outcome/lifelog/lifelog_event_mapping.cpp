// Domain: judgment-outcome
//@implements SPEC-GENIUS-OUTCOME-LIFELOG
#include "outcome/lifelog/lifelog_event_mapping.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <optional>
#include <set>
#include <utility>

#include "outcome/lifelog/memoria_lifelog_client.hpp"
#include "text/js_date.hpp"
#include "text/js_number.hpp"
#include "text/js_string.hpp"

namespace gn::outcome {
namespace {

constexpr std::size_t MAX_EVENT_TEXT = 300;	//UTF-16 の符号単位
constexpr std::size_t MAX_APPS_PER_DAY = 10;

std::string clip(std::string_view text) { return text::js_slice_utf16(text::js_trim(text::js_collapse_spaces(text)), MAX_EVENT_TEXT); }

std::string string_field(const json::Value& object, std::string_view key) {
	const json::Value* value = object.find(key);
	return value != nullptr && value->is_string() ? value->as_string() : std::string();
}

double number_field(const json::Value& object, std::string_view key) {
	const json::Value* value = object.find(key);
	return value != nullptr && value->is_number() && std::isfinite(value->as_number()) ? value->as_number() : 0;
}

std::optional<std::string> id_field(const json::Value& object) {
	const json::Value* value = object.find("id");
	if (value != nullptr && value->is_number()) return text::js_number_to_string(value->as_number());
	if (value != nullptr && value->is_string() && !value->as_string().empty()) return value->as_string();
	return std::nullopt;
}

const json::Value& require_object(const json::Value& value, std::string_view label) {
	if (!value.is_object()) throw LifelogReadError("Memoria " + std::string(label) + " item must be an object");
	return value;
}

std::string minutes_text(double seconds) { return text::js_number_to_string(std::round(seconds / 60)) + " 分"; }

std::string activity_label(const std::string& kind) {
	static const std::map<std::string, std::string, std::less<>> labels{
		{ "git_commit", "コミット" }, { "claude_code_prompt", "コーディングエージェントへの依頼" }, { "codex_prompt", "コーディングエージェントへの依頼" },
		{ "gemini_prompt", "コーディングエージェントへの依頼" }, { "task_created", "タスクを作った" }, { "task_done", "タスクを終えた" },
		{ "task_updated", "タスクを変えた" },
	};
	const auto found = labels.find(kind);
	return found == labels.end() ? std::string("行動") : found->second;
}

std::string task_status_label(const std::string& status) {
	if (status == "done") return "完了";
	if (status == "doing") return "作業中";
	return "未着手";
}

}

const json::Value::Array& require_items(const json::Value& payload, std::string_view key, std::string_view label) {
	const json::Value* items = payload.find(key);
	if (items == nullptr || !items->is_array()) {
		throw LifelogReadError("Memoria " + std::string(label) + " response must contain a " + std::string(key) + " array");
	}
	return items->as_array();
}

std::string local_date_of(const json::Value* value) {
	if (value == nullptr || !value->is_string()) return {};
	std::string text = value->as_string();
	//SQLite の datetime('now') は UTC を時差なしで書く。JS の読み方ではローカル時刻になるので Z を足す
	if (text.size() >= 16 && text.size() <= 23 && text[10] == ' ') text += "Z";
	const std::optional<double> parsed = text::js_date_parse(text);
	return parsed ? text::iso_date_of_day(text::local_day_number(*parsed)) : std::string();
}

void append_activity_events(const json::Value::Array& items, const std::string& date, std::vector<LifelogEvent>& out) {
	std::map<std::string, std::int64_t> discord;
	for (const json::Value& item : items) {
		const json::Value& event = require_object(item, "activity event");
		const std::string kind = string_field(event, "kind");
		if (kind.empty()) throw LifelogReadError("Memoria activity event has no kind");
		if (kind.starts_with("discord_")) {
			discord[kind] += 1;
			continue;
		}
		out.push_back({ .kind = kind, .date = date, .memoria_id = id_field(event), .text = clip(activity_label(kind) + ": " + string_field(event, "content")) });
	}
	for (const auto& [kind, count] : discord) {
		const std::string label = kind == "discord_message" ? "発言" : kind == "discord_voice" ? "通話" : kind == "discord_reaction" ? "反応" : "在席";
		out.push_back({ .kind = kind, .date = date, .memoria_id = std::nullopt, .text = "Discord の" + label + " " + std::to_string(count) + " 件" });
	}
}

void append_work_time(const json::Value& payload, const std::string& date, std::vector<LifelogEvent>& out) {
	const json::Value::Array& by_kind = require_items(payload, "by_kind", "work-time");
	const double total = number_field(payload, "work_total_sec");
	if (total <= 0) return;
	std::string text = "作業時間 " + minutes_text(total);
	std::string detail;
	for (const json::Value& item : by_kind) {
		const double seconds = number_field(require_object(item, "work-time"), "total_sec");
		if (seconds > 0) detail += (detail.empty() ? "" : "、") + string_field(item, "kind") + " " + minutes_text(seconds);
	}
	if (!detail.empty()) text += " (" + detail + ")";
	out.push_back({ .kind = "work_time", .date = date, .memoria_id = std::nullopt, .text = clip(text) });
}

void append_apps(const json::Value::Array& items, const std::string& date, std::vector<LifelogEvent>& out) {
	std::vector<std::pair<double, std::string>> apps;
	for (const json::Value& item : items) {
		const double seconds = number_field(require_object(item, "apps"), "total_sec");
		const std::string name = string_field(item, "process_name");
		if (seconds > 0 && !name.empty()) apps.emplace_back(seconds, name);
	}
	std::ranges::stable_sort(apps, std::ranges::greater{}, &std::pair<double, std::string>::first);
	if (apps.size() > MAX_APPS_PER_DAY) apps.resize(MAX_APPS_PER_DAY);
	std::string text;
	for (const auto& [seconds, name] : apps) text += (text.empty() ? "使ったアプリ: " : "、") + name + " " + minutes_text(seconds);
	if (!text.empty()) out.push_back({ .kind = "app", .date = date, .memoria_id = std::nullopt, .text = clip(text) });
}

void append_games(const json::Value::Array& items, const std::string& date, std::vector<LifelogEvent>& out) {
	for (const json::Value& item : items) {
		const std::string title = string_field(require_object(item, "games"), "title");
		if (title.empty()) continue;
		const double minutes = number_field(item, "duration_min");
		std::string text = "遊んだゲーム: " + title;
		if (minutes > 0) text += " " + text::js_number_to_string(minutes) + " 分";
		out.push_back({ .kind = "game", .date = date, .memoria_id = std::nullopt, .text = clip(text) });
	}
}

void append_browsing(const json::Value& payload, const std::string& date, std::vector<LifelogEvent>& out) {
	//見たページの URL と題は使わず、サイトの名前と種類だけを読む (§3「期間中に見たサイトの種類」)
	std::map<std::string, std::string> sites;
	for (const json::Value& visit : require_items(payload, "visits", "browsing")) {
		const std::string domain = string_field(require_object(visit, "browsing"), "domain");
		const json::Value* catalog = visit.find("catalog");
		if (domain.empty() || catalog == nullptr || !catalog->is_object()) continue;
		const std::string name = string_field(*catalog, "site_name");
		const std::string kind = string_field(*catalog, "kind");
		std::string label = name;
		if (!kind.empty()) label += (label.empty() ? "" : "、") + kind;
		if (!label.empty()) sites.emplace(domain, label);
	}
	for (const json::Value& item : require_items(payload, "top_domains", "browsing")) {
		const std::string domain = string_field(require_object(item, "browsing"), "domain");
		if (domain.empty()) continue;
		std::string text = "見たサイト: " + domain;
		if (const auto site = sites.find(domain); site != sites.end()) text += " (" + site->second + ")";
		text += " " + text::js_number_to_string(number_field(item, "pages")) + " ページ";
		out.push_back({ .kind = "browsing", .date = date, .memoria_id = std::nullopt, .text = clip(text) });
	}
}

void append_server_events(const json::Value::Array& items, const std::string& date, std::vector<LifelogEvent>& out) {
	for (const json::Value& item : items) {
		const std::string type = string_field(require_object(item, "server-events"), "type");
		out.push_back({ .kind = "server_event", .date = date, .memoria_id = id_field(item), .text = clip("サーバの出来事: " + type) });
	}
}

void append_locations(const json::Value::Array& points, const std::string& date, std::vector<LifelogEvent>& out) {
	std::set<std::string> seen;
	for (const json::Value& point : points) {
		const std::string place = clip(string_field(require_object(point, "locations"), "place_name"));
		if (place.empty() || !seen.insert(place).second) continue;
		out.push_back({ .kind = "location", .date = date, .memoria_id = id_field(point), .text = clip("行った場所: " + place) });
	}
}

void append_meals(const json::Value::Array& meals, const LifelogDates& dates, std::vector<LifelogEvent>& out) {
	for (const json::Value& meal : meals) {
		const std::string date = local_date_of(require_object(meal, "meals").find("eaten_at"));
		if (!dates.contains(date)) continue;
		std::string description = string_field(meal, "user_corrected_description");
		if (description.empty()) description = string_field(meal, "description");
		if (description.empty()) description = string_field(meal, "user_note");
		out.push_back({ .kind = "meal", .date = date, .memoria_id = id_field(meal), .text = clip("食事: " + description) });
	}
}

void append_tasks(const json::Value::Array& tasks, const LifelogDates& dates, std::vector<LifelogEvent>& out) {
	for (const json::Value& task : tasks) {
		const std::string date = local_date_of(require_object(task, "tasks").find("updated_at"));
		if (!dates.contains(date)) continue;
		out.push_back({ .kind = "task", .date = date, .memoria_id = id_field(task),
			.text = clip("タスク (" + task_status_label(string_field(task, "status")) + "): " + string_field(task, "title")) });
	}
}

void append_trend(const json::Value::Array& items, const TrendField& field, const std::string& before_first, const std::string& decided,
	const std::string& last, std::vector<LifelogEvent>& out) {
	double before_sum = 0;
	double after_sum = 0;
	int before_days = 0;
	int after_days = 0;
	for (const json::Value& item : items) {
		const std::string date = string_field(require_object(item, field.kind), "date");
		const json::Value* value = item.find(field.field);
		if (value == nullptr || !value->is_number() || date < before_first || date > last) continue;
		(date < decided ? before_sum : after_sum) += value->as_number();
		(date < decided ? before_days : after_days) += 1;
	}
	if (before_days == 0 || after_days == 0 || (before_sum <= 0 && after_sum <= 0)) return;
	const auto average = [&](double sum, int days) {
		return text::js_number_to_string(std::round(sum / days * 10) / 10) + " " + std::string(field.unit) + " (" + std::to_string(days) + " 日の平均)";
	};
	out.push_back({ .kind = std::string(field.kind), .date = last, .memoria_id = std::nullopt,
		.text = std::string(field.label) + ": 判断の前 " + average(before_sum, before_days) + "、判断の後 " + average(after_sum, after_days) });
}

}
