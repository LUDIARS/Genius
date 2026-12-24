// Domain: native-foundation
#include "text/js_date.hpp"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <ctime>
#include <string>
#include <vector>

#include "text/code_points.hpp"

namespace gn::text {
namespace {

constexpr double MS_PER_DAY = 86400000.0;

//proleptic グレゴリオ暦の日数 (1970-01-01 を 0)。month は 1〜12、day は 1 から (月末を越えても数える)
long long days_from_civil(long long year, int month, int day) {
	year -= month <= 2 ? 1 : 0;
	const long long era = (year >= 0 ? year : year - 399) / 400;
	const long long yoe = year - era * 400;
	const long long doy = (153 * (month + (month > 2 ? -3 : 9)) + 2) / 5 + day - 1;
	const long long doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
	return era * 146097 + doe - 719468;
}

struct Cursor {
	std::string_view s;
	std::size_t i = 0;

	bool at_end() const { return i >= s.size(); }
	char peek() const { return at_end() ? '\0' : s[i]; }
	bool eat(char c) {
		if (peek() != c) return false;
		++i;
		return true;
	}
	//ちょうど n 桁の数
	std::optional<long long> digits(std::size_t n) {
		if (i + n > s.size()) return std::nullopt;
		long long value = 0;
		for (std::size_t k = 0; k < n; ++k) {
			const char c = s[i + k];
			if (c < '0' || c > '9') return std::nullopt;
			value = value * 10 + (c - '0');
		}
		i += n;
		return value;
	}
};

struct Fields {
	long long year = 0;
	int month = 1;
	int day = 1;
	bool has_time = false;
	int hour = 0;
	int minute = 0;
	int second = 0;
	int millisecond = 0;
	std::optional<int> offset_minutes;	//無ければローカル時刻
};

bool parse_date(Cursor& c, Fields& f, bool allow_partial) {
	if (c.peek() == '+' || c.peek() == '-') {
		const bool negative = c.peek() == '-';
		++c.i;
		const auto year = c.digits(6);
		if (!year || (negative && *year == 0)) return false;	//-000000 は不可
		f.year = negative ? -*year : *year;
	} else {
		const auto year = c.digits(4);
		if (!year) return false;
		f.year = *year;
	}
	if (!c.eat('-')) return allow_partial;
	const auto month = c.digits(2);
	if (!month || *month < 1 || *month > 12) return false;
	f.month = static_cast<int>(*month);
	if (!c.eat('-')) return allow_partial;
	const auto day = c.digits(2);
	if (!day || *day < 1 || *day > 31) return false;
	f.day = static_cast<int>(*day);
	return true;
}

bool parse_time(Cursor& c, Fields& f) {
	const auto hour = c.digits(2);
	if (!hour || !c.eat(':')) return false;
	const auto minute = c.digits(2);
	if (!minute || *hour > 24 || *minute > 59) return false;
	f.has_time = true;
	f.hour = static_cast<int>(*hour);
	f.minute = static_cast<int>(*minute);
	if (c.eat(':')) {
		const auto second = c.digits(2);
		if (!second || *second > 59) return false;
		f.second = static_cast<int>(*second);
		if (c.eat('.')) {
			//小数は 1 桁以上。ms までを取り、残りの桁は捨てる (V8 と同じ)
			std::size_t count = 0;
			int ms = 0;
			while (!c.at_end() && c.peek() >= '0' && c.peek() <= '9') {
				if (count < 3) ms = ms * 10 + (c.peek() - '0');
				++count;
				++c.i;
			}
			if (count == 0) return false;
			for (std::size_t k = count; k < 3; ++k) ms *= 10;
			f.millisecond = ms;
		}
	}
	if (f.hour == 24 && (f.minute != 0 || f.second != 0 || f.millisecond != 0)) return false;
	return true;
}

bool parse_zone(Cursor& c, Fields& f) {
	if (c.eat('Z') || c.eat('z')) {
		f.offset_minutes = 0;
		return true;
	}
	if (c.peek() != '+' && c.peek() != '-') return true;
	const int sign = c.peek() == '-' ? -1 : 1;
	++c.i;
	const auto hours = c.digits(2);
	if (!hours) return false;
	c.eat(':');
	const auto minutes = c.digits(2);
	if (!minutes || *hours > 23 || *minutes > 59) return false;
	f.offset_minutes = sign * static_cast<int>(*hours * 60 + *minutes);
	return true;
}

//ES の日時の書式 (前後の空白は不可)
std::optional<Fields> parse_iso(std::string_view text) {
	Cursor c{ text };
	Fields f;
	if (!parse_date(c, f, true)) return std::nullopt;
	if (c.at_end()) return f;	//日付だけ (UTC)
	if (!(c.eat('T') || c.eat('t'))) return std::nullopt;
	if (!parse_time(c, f) || !parse_zone(c, f) || !c.at_end()) return std::nullopt;
	return f;
}

std::size_t skip_spaces(std::string_view s, std::size_t i) {
	while (i < s.size()) {
		const auto cp = next_code_point(s, i);
		if (!is_js_space(cp.value)) break;
		i += cp.length;
	}
	return i;
}

//SQLite の datetime('now') の形 (前後と日付と時刻の間は JS の空白)
std::optional<Fields> parse_space_separated(std::string_view text) {
	std::size_t start = skip_spaces(text, 0);
	Cursor c{ text, start };
	Fields f;
	if (!parse_date(c, f, false)) return std::nullopt;
	const std::size_t after_date = c.i;
	c.i = skip_spaces(text, c.i);
	if (c.i == after_date) return std::nullopt;
	if (!parse_time(c, f) || !parse_zone(c, f)) return std::nullopt;
	if (skip_spaces(text, c.i) != text.size()) return std::nullopt;
	return f;
}

struct Civil {
	long long year;
	int month;	//1〜12
	int day;	//1〜31
};

Civil civil_from_days(long long days) {
	const long long z = days + 719468;
	const long long era = (z >= 0 ? z : z - 146096) / 146097;
	const long long doe = z - era * 146097;
	const long long yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
	const long long doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
	const long long mp = (5 * doy + 2) / 153;
	const int month = static_cast<int>(mp < 10 ? mp + 3 : mp - 9);
	return { yoe + era * 400 + (month <= 2 ? 1 : 0), month, static_cast<int>(doy - (153 * mp + 2) / 5 + 1) };
}

//この TZ での utc_ms の時点の時差 (分ではなく ms)
double local_offset_ms(double utc_ms) {
	const auto seconds = static_cast<std::time_t>(std::floor(utc_ms / 1000.0));
	std::tm local{};
#ifdef _WIN32
	if (localtime_s(&local, &seconds) != 0) return 0;
	std::tm copy = local;
	const std::time_t as_utc = _mkgmtime(&copy);
	return static_cast<double>(as_utc - seconds) * 1000.0;
#else
	if (localtime_r(&seconds, &local) == nullptr) return 0;
	return static_cast<double>(local.tm_gmtoff) * 1000.0;
#endif
}

//ローカルの壁時計の時刻 (UTC として数えた ms) を UTC にする。重なりは早い方、飛ぶ時刻は切り替わり前の時差
double local_to_utc(double local_ms) {
	const double before = local_offset_ms(local_ms - MS_PER_DAY);
	const double after = local_offset_ms(local_ms + MS_PER_DAY);
	std::vector<double> candidates;
	for (const double offset : { before, after }) {
		const double utc = local_ms - offset;
		if (local_offset_ms(utc) == offset) candidates.push_back(utc);
	}
	if (candidates.empty()) return local_ms - before;
	double best = candidates.front();
	for (const double candidate : candidates) best = std::fmin(best, candidate);
	return best;
}

}

std::optional<double> js_date_parse(std::string_view text) {
	auto fields = parse_iso(text);
	if (!fields) fields = parse_space_separated(text);
	if (!fields) return std::nullopt;
	const Fields& f = *fields;
	const double day_ms = static_cast<double>(days_from_civil(f.year, f.month, 1) + (f.day - 1)) * MS_PER_DAY;
	const double time_ms = ((f.hour * 60.0 + f.minute) * 60.0 + f.second) * 1000.0 + f.millisecond;
	double value = day_ms + time_ms;
	if (f.has_time && !f.offset_minutes) {
		value = local_to_utc(value);
	} else if (f.offset_minutes) {
		value -= *f.offset_minutes * 60000.0;
	}
	//Date の範囲 (±8.64e15 ms) の外は NaN
	if (!std::isfinite(value) || std::fabs(value) > 8.64e15) return std::nullopt;
	return value;
}

long long local_day_number(double epoch_ms) {
	return static_cast<long long>(std::floor((epoch_ms + local_offset_ms(epoch_ms)) / MS_PER_DAY));
}

LocalYearMonth local_year_month(double epoch_ms) {
	const Civil civil = civil_from_days(local_day_number(epoch_ms));
	return { civil.year, civil.month };
}

std::string iso_date_of_day(long long day) {
	const Civil civil = civil_from_days(day);
	const auto padded = [](long long value, std::size_t width) {
		std::string text = std::to_string(value);
		if (text.size() < width) text.insert(0, width - text.size(), '0');
		return text;
	};
	return padded(civil.year, 4) + "-" + padded(civil.month, 2) + "-" + padded(civil.day, 2);
}

}
