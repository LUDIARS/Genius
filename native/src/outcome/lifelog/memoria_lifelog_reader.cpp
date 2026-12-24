// Domain: judgment-outcome
#include "outcome/lifelog/memoria_lifelog_reader.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <initializer_list>
#include <optional>
#include <stdexcept>
#include <string_view>
#include <utility>

#include "outcome/lifelog/lifelog_event_mapping.hpp"
#include "text/js_date.hpp"

namespace gn::outcome {
namespace {

constexpr int EVENT_PAGE_SIZE = 1'000;	//Memoria の上限
constexpr int MEAL_PAGE_SIZE = 500;
constexpr int TASK_PAGE_SIZE = 200;
constexpr int MAX_PAGES = 1'000;

//activity/events が出す種類 (Memoria の server/routes/visit.ts)。1 件も無かった種類を飛ばしたと書くために持つ
constexpr std::array<std::string_view, 11> ACTIVITY_KINDS{ "git_commit", "claude_code_prompt", "codex_prompt", "gemini_prompt", "task_created", "task_done",
	"task_updated", "discord_message", "discord_presence", "discord_voice", "discord_reaction" };

constexpr TrendField WORK_HOURS{ .kind = "trend_work_hours", .field = "minutes", .label = "1 日の作業時間", .unit = "分" };
constexpr TrendField GPS_WALKING{ .kind = "trend_gps_walking", .field = "walking_minutes", .label = "1 日に歩いた時間", .unit = "分" };

}

MemoriaLifelogReader::MemoriaLifelogReader(MemoriaLifelogClientOptions options) : client_(std::move(options)) {}

LifelogCollection MemoriaLifelogReader::collect(const LifelogPeriod& period, std::int64_t now) const {
	if (period.from > period.to) throw std::invalid_argument("lifelog period must not be reversed");
	const long long first_day = text::local_day_number(static_cast<double>(period.from));
	const long long last_day = text::local_day_number(static_cast<double>(period.to));
	const LifelogDates dates{ .first = text::iso_date_of_day(first_day), .last = text::iso_date_of_day(last_day) };
	LifelogCollection collection;
	std::vector<LifelogEvent>& events = collection.events;

	//日ごとの API。404 なら以後の日も訊かない
	const auto each_day = [&](const std::string& path, const std::string& extra, const std::function<void(const json::Value&, const std::string&)>& append) {
		for (long long day = first_day; day <= last_day; ++day) {
			const std::string date = text::iso_date_of_day(day);
			const std::optional<json::Value> payload = client_.get(path + "?date=" + date + extra);
			if (!payload) return;
			append(*payload, date);
		}
	};
	//ページ送りの API
	const auto each_page = [&](const std::string& path, std::string_view key, int page_size, const std::function<void(const json::Value::Array&)>& append) {
		std::size_t offset = 0;
		for (int page = 0; page < MAX_PAGES; ++page) {
			const char separator = path.find('?') == std::string::npos ? '?' : '&';
			const std::optional<json::Value> payload =
				client_.get(path + separator + "limit=" + std::to_string(page_size) + "&offset=" + std::to_string(offset));
			if (!payload) return;
			const json::Value::Array& items = require_items(*payload, key, path.substr(0, path.find('?')));
			append(items);
			offset += items.size();
			//total があればそれで、無ければ 1 ページに満たないことで終わりを知る。空のページは必ず終わり
			const json::Value* total = payload->find("total");
			const bool complete = total != nullptr && total->is_number() ? static_cast<double>(offset) >= total->as_number()
																		   : items.size() < static_cast<std::size_t>(page_size);
			if (complete || items.empty()) return;
		}
		throw LifelogReadError("Memoria pagination exceeded " + std::to_string(MAX_PAGES) + " pages: " + path.substr(0, path.find('?')));
	};

	for (long long day = first_day; day <= last_day; ++day) {
		const std::string date = text::iso_date_of_day(day);
		//Discord は 1 日の件数にまとめるので、ページをまたいで集めてから出来事にする
		json::Value::Array items;
		each_page("/api/activity/events?date=" + date, "items", EVENT_PAGE_SIZE,
			[&](const json::Value::Array& page) { items.insert(items.end(), page.begin(), page.end()); });
		append_activity_events(items, date, events);
	}
	each_day("/api/activity/work-time", "", [&](const json::Value& payload, const std::string& date) { append_work_time(payload, date, events); });
	each_day("/api/activity/apps", "",
		[&](const json::Value& payload, const std::string& date) { append_apps(require_items(payload, "items", "apps"), date, events); });
	each_day("/api/activity/games", "",
		[&](const json::Value& payload, const std::string& date) { append_games(require_items(payload, "items", "games"), date, events); });
	each_day("/api/worklog/browsing", "&visit_limit=2000&revisit_limit=1&domain_limit=30",
		[&](const json::Value& payload, const std::string& date) { append_browsing(payload, date, events); });
	each_day("/api/worklog/server-events", "",
		[&](const json::Value& payload, const std::string& date) { append_server_events(require_items(payload, "items", "server-events"), date, events); });

	//位置は点のある日だけ読む (days が無い古い Memoria では飛ばす)
	const long long today = text::local_day_number(static_cast<double>(now));
	if (const auto payload = client_.get("/api/locations/days?limit=3650")) {
		for (const json::Value& item : require_items(*payload, "days", "locations/days")) {
			const json::Value* day = item.find("day");
			if (day == nullptr || !day->is_string() || !dates.contains(day->as_string())) continue;
			const auto points = client_.get("/api/locations?date=" + day->as_string());
			if (points) append_locations(require_items(*points, "points", "locations"), day->as_string(), events);
		}
	}
	//eaten_at は文字列で比べられるので (UTC の綴りとローカルの綴りが混ざる)、前後 1 日広く取ってローカルの日付で絞る
	each_page("/api/meals?from=" + text::iso_date_of_day(first_day - 1) + "&to=" + text::iso_date_of_day(last_day + 2), "meals", MEAL_PAGE_SIZE,
		[&](const json::Value::Array& meals) { append_meals(meals, dates, events); });
	each_page("/api/tasks?kind=all", "items", TASK_PAGE_SIZE, [&](const json::Value::Array& tasks) { append_tasks(tasks, dates, events); });

	const long long length = last_day - first_day + 1;
	const std::string before_first = text::iso_date_of_day(first_day - length);
	const std::string trend_days = std::to_string(std::max(1LL, today - (first_day - length) + 1));
	for (const auto& [path, field] : { std::pair{ "/api/trends/work-hours", WORK_HOURS }, std::pair{ "/api/trends/gps-walking", GPS_WALKING } }) {
		if (const auto payload = client_.get(path + ("?days=" + trend_days))) {
			append_trend(require_items(*payload, "items", path), field, before_first, dates.first, dates.last, events);
		}
	}

	std::ranges::stable_sort(events, {}, &LifelogEvent::date);
	const auto note_if_missing = [&](std::string_view kind) {
		if (std::ranges::find(events, kind, &LifelogEvent::kind) == events.end()) collection.skipped_kinds.emplace_back(kind);
	};
	for (const std::string_view kind : ACTIVITY_KINDS) note_if_missing(kind);
	for (const std::string_view kind : { "work_time", "app", "game", "browsing", "server_event", "location", "meal", "task" }) note_if_missing(kind);
	note_if_missing(WORK_HOURS.kind);
	note_if_missing(GPS_WALKING.kind);
	return collection;
}

}
