// Domain: native-foundation
#include "text/js_iso_string.hpp"

#include <cstdio>
#include <stdexcept>

namespace gn::text {
namespace {

constexpr std::int64_t MAX_DATE_MS = 8'640'000'000'000'000;
constexpr std::int64_t MS_PER_DAY = 86'400'000;

struct Civil {
	std::int64_t year;
	int month;
	int day;
};

//Howard Hinnant の civil_from_days (1970-01-01 起点の日数 → 先発グレゴリオ暦)
Civil civil_from_days(std::int64_t days) {
	days += 719468;
	const std::int64_t era = (days >= 0 ? days : days - 146096) / 146097;
	const std::int64_t day_of_era = days - era * 146097;
	const std::int64_t year_of_era = (day_of_era - day_of_era / 1460 + day_of_era / 36524 - day_of_era / 146096) / 365;
	const std::int64_t day_of_year = day_of_era - (365 * year_of_era + year_of_era / 4 - year_of_era / 100);
	const std::int64_t mp = (5 * day_of_year + 2) / 153;
	const int day = static_cast<int>(day_of_year - (153 * mp + 2) / 5 + 1);
	const int month = static_cast<int>(mp < 10 ? mp + 3 : mp - 9);
	return { year_of_era + era * 400 + (month <= 2 ? 1 : 0), month, day };
}

}

std::string js_iso_string(std::int64_t epoch_ms) {
	if (epoch_ms > MAX_DATE_MS || epoch_ms < -MAX_DATE_MS) throw std::out_of_range("Invalid time value");
	std::int64_t days = epoch_ms / MS_PER_DAY;
	std::int64_t rest = epoch_ms % MS_PER_DAY;
	if (rest < 0) {
		rest += MS_PER_DAY;
		days -= 1;
	}
	const Civil date = civil_from_days(days);
	const int hours = static_cast<int>(rest / 3'600'000);
	const int minutes = static_cast<int>(rest / 60'000 % 60);
	const int seconds = static_cast<int>(rest / 1000 % 60);
	const int millis = static_cast<int>(rest % 1000);
	char year[16];
	if (date.year >= 0 && date.year <= 9999) {
		std::snprintf(year, sizeof year, "%04lld", static_cast<long long>(date.year));
	} else {
		std::snprintf(year, sizeof year, "%c%06lld", date.year < 0 ? '-' : '+', static_cast<long long>(date.year < 0 ? -date.year : date.year));
	}
	char buffer[80];
	std::snprintf(buffer, sizeof buffer, "%s-%02d-%02dT%02d:%02d:%02d.%03dZ", year, date.month, date.day, hours, minutes, seconds, millis);
	return buffer;
}

}
