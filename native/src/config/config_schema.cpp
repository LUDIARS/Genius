// Domain: configuration
#include "config/config_schema.hpp"

#include <cmath>
#include <initializer_list>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "config/allowed_origin.hpp"
#include "config/errors.hpp"
#include "text/js_string.hpp"

namespace gn::config {
namespace {

using portus::Json;

//既定値 (TS の .default(...) と同じ値)
constexpr std::string_view DEFAULT_BIND_HOST = "127.0.0.1";	//server 節が無ければ loopback 限定

//数の範囲。gt / lt は端を含まない、ge / le は含む
struct Bounds {
	std::optional<double> gt{};
	std::optional<double> ge{};
	std::optional<double> lt{};
	std::optional<double> le{};
};

std::string describe(const Bounds& b) {
	std::string out;
	const auto add = [&](const char* op, double v) {
		if (!out.empty()) out += " and ";
		std::string text = std::to_string(v);
		while (text.find('.') != std::string::npos && (text.back() == '0' || text.back() == '.')) {
			const bool dot = text.back() == '.';
			text.pop_back();
			if (dot) break;
		}
		out += std::string(op) + " " + text;
	};
	if (b.gt) add(">", *b.gt);
	if (b.ge) add(">=", *b.ge);
	if (b.lt) add("<", *b.lt);
	if (b.le) add("<=", *b.le);
	return out;
}

bool within(double v, const Bounds& b) {
	return (!b.gt || v > *b.gt) && (!b.ge || v >= *b.ge) && (!b.lt || v < *b.lt) && (!b.le || v <= *b.le);
}

//1 つのオブジェクトを読む。問題は共有の一覧へ積み、読めなかった項目は型の既定値を返す
//(どれか 1 つでも問題があれば最後に ConfigError になるので、その値は使われない)
class ObjectReader {
public:
	ObjectReader(const Json& object, std::string path, std::vector<std::string>& issues, std::initializer_list<std::string_view> keys)
		: object_(object), path_(std::move(path)), issues_(issues) {
		for (const auto& [key, value] : object.members()) {
			(void)value;
			bool known = false;
			for (const auto k : keys) known = known || k == key;
			if (!known) issue("", "Unrecognized key: \"" + key + "\"");
		}
	}

	//必須の文字列 (空白を落として 1 文字以上)
	std::string required_string(std::string_view key) {
		const Json* v = object_.find(key);
		if (v == nullptr) return missing(key, "string");
		return string_value(key, *v).value_or("");
	}

	std::string string_or(std::string_view key, std::string_view fallback) {
		const Json* v = object_.find(key);
		if (v == nullptr) return std::string(fallback);
		return string_value(key, *v).value_or("");
	}

	//null を取る文字列。optional なら省略で null、そうでなければ省略は問題
	std::optional<std::string> nullable_string(std::string_view key, bool optional, std::size_t max_length = 0) {
		const Json* v = object_.find(key);
		if (v == nullptr) {
			if (!optional) missing(key, "string or null");
			return std::nullopt;
		}
		if (v->is_null()) return std::nullopt;
		auto s = string_value(key, *v);
		if (s && max_length > 0 && s->size() > max_length) {
			issue(key, "Too big: expected string to have <=" + std::to_string(max_length) + " characters");
		}
		return s;
	}

	//列挙。zod の enum は空白を落とさない
	std::string enumeration(std::string_view key, std::initializer_list<std::string_view> options, std::optional<std::string_view> fallback) {
		const Json* v = object_.find(key);
		if (v == nullptr) {
			if (fallback) return std::string(*fallback);
			return missing(key, "one of " + join(options));
		}
		if (v->is_string()) {
			for (const auto o : options) if (v->as_string() == o) return v->as_string();
		}
		issue(key, "Invalid option: expected one of " + join(options));
		return "";
	}

	std::int64_t integer(std::string_view key, const Bounds& bounds, std::optional<std::int64_t> fallback) {
		const Json* v = object_.find(key);
		if (v == nullptr) {
			if (fallback) return *fallback;
			missing(key, "int");
			return 0;
		}
		return integer_value(key, *v, bounds).value_or(0);
	}

	//null を取り、省略で null になる整数 (embedding.numGpu)
	std::optional<std::int64_t> nullable_integer(std::string_view key, const Bounds& bounds) {
		const Json* v = object_.find(key);
		if (v == nullptr || v->is_null()) return std::nullopt;
		return integer_value(key, *v, bounds);
	}

	double number(std::string_view key, const Bounds& bounds, double fallback) {
		const Json* v = object_.find(key);
		if (v == nullptr) return fallback;
		if (!v->is_number() || !std::isfinite(v->as_number())) {
			issue(key, "Invalid input: expected number");
			return 0;
		}
		if (!within(v->as_number(), bounds)) issue(key, "Too small or too big: expected number " + describe(bounds));
		return v->as_number();
	}

	bool boolean(std::string_view key, bool fallback) {
		const Json* v = object_.find(key);
		if (v == nullptr) return fallback;
		if (!v->is_bool()) {
			issue(key, "Invalid input: expected boolean");
			return false;
		}
		return v->as_bool();
	}

	//入れ子の節。必須で無ければ問題として nullptr、optional で無ければ nullptr (呼び出し側が既定値を使う)
	const Json* section(std::string_view key, bool optional) {
		const Json* v = object_.find(key);
		if (v == nullptr) {
			if (!optional) missing(key, "object");
			return nullptr;
		}
		if (!v->is_object()) {
			issue(key, "Invalid input: expected object");
			return nullptr;
		}
		return v;
	}

	const Json* raw(std::string_view key) const { return object_.find(key); }

	std::string path_of(std::string_view key) const { return path_.empty() ? std::string(key) : path_ + "." + std::string(key); }

	void issue(std::string_view key, const std::string& message) {
		const std::string at = key.empty() ? path_ : path_of(key);
		issues_.push_back("✖ " + message + (at.empty() ? "" : "\n  → at " + at));
	}

	std::vector<std::string>& issues() { return issues_; }

private:
	static std::string join(std::initializer_list<std::string_view> options) {
		std::string out;
		for (const auto o : options) out += (out.empty() ? "\"" : "|\"") + std::string(o) + "\"";
		return out;
	}

	std::string missing(std::string_view key, const std::string& expected) {
		issue(key, "Invalid input: expected " + expected + ", received undefined");
		return "";
	}

	std::optional<std::string> string_value(std::string_view key, const Json& v) {
		if (!v.is_string()) {
			issue(key, "Invalid input: expected string");
			return std::nullopt;
		}
		std::string s = text::js_trim(v.as_string());
		if (s.empty()) {
			issue(key, "Too small: expected string to have >=1 characters");
			return std::nullopt;
		}
		return s;
	}

	std::optional<std::int64_t> integer_value(std::string_view key, const Json& v, const Bounds& bounds) {
		constexpr double max_safe = 9007199254740991.0;
		if (!v.is_number() || !std::isfinite(v.as_number()) || std::floor(v.as_number()) != v.as_number() || std::fabs(v.as_number()) > max_safe) {
			issue(key, "Invalid input: expected int");
			return std::nullopt;
		}
		if (!within(v.as_number(), bounds)) {
			issue(key, "Too small or too big: expected int " + describe(bounds));
			return std::nullopt;
		}
		return static_cast<std::int64_t>(v.as_number());
	}

	const Json& object_;
	std::string path_;
	std::vector<std::string>& issues_;
};

const Json& empty_object() {
	static const Json empty = Json::object();
	return empty;
}

//省略された節は空オブジェクトとして読む (各項目の既定値 = TS の節の既定値)
const Json& or_empty(const Json* section) { return section != nullptr ? *section : empty_object(); }

ServerConfig parse_server(const Json* section, std::vector<std::string>& issues) {
	ObjectReader r(or_empty(section), "server", issues, { "bindHost", "allowedOrigins" });
	ServerConfig server;
	server.bind_host = r.string_or("bindHost", DEFAULT_BIND_HOST);
	const Json* origins = r.raw("allowedOrigins");
	if (origins == nullptr) return server;
	if (!origins->is_array()) {
		r.issue("allowedOrigins", "Invalid input: expected array");
		return server;
	}
	std::size_t index = 0;
	for (const auto& item : origins->items()) {
		const std::string label = "server.allowedOrigins[" + std::to_string(index) + "]";
		if (!item.is_string() || text::js_trim(item.as_string()).empty()) {
			r.issue("allowedOrigins", label + " must be a non-empty string");
		} else {
			//@implements SPEC-GENIUS-HTTP-ORIGIN-BOUNDARY
			try {
				server.allowed_origins.push_back(normalize_allowed_origin(text::js_trim(item.as_string()), label));
			} catch (const ConfigError& error) {
				r.issue("allowedOrigins", error.what());
			}
		}
		++index;
	}
	return server;
}

EmbeddingConfig parse_embedding(const Json* section, std::vector<std::string>& issues) {
	EmbeddingConfig embedding;
	if (section == nullptr) return embedding;
	ObjectReader r(*section, "embedding", issues, { "baseUrl", "model", "dim", "numGpu", "keepAlive" });
	embedding.base_url = r.required_string("baseUrl");
	embedding.model = r.required_string("model");
	const Json* dim = r.raw("dim");
	if (dim == nullptr || !dim->is_number() || dim->as_number() != 1024.0) r.issue("dim", "Invalid input: expected 1024");
	embedding.num_gpu = r.nullable_integer("numGpu", { .ge = 0 });
	embedding.keep_alive = r.nullable_string("keepAlive", true);
	return embedding;
}

DistillConfig parse_distill(const Json* section, std::vector<std::string>& issues) {
	DistillConfig distill;
	if (section == nullptr) return distill;
	ObjectReader r(*section, "distill", issues, { "backend", "model", "sensitiveCheckModel", "ollamaModel" });
	distill.backend = r.enumeration("backend", { "claude-cli", "ollama" }, std::nullopt);
	distill.model = r.required_string("model");
	distill.sensitive_check_model = r.required_string("sensitiveCheckModel");
	distill.ollama_model = r.required_string("ollamaModel");
	return distill;
}

ClassifierConfig parse_classifier(const Json* section, std::vector<std::string>& issues) {
	ObjectReader r(or_empty(section), "classifier", issues, { "backend", "apiKey", "model", "baseUrl", "timeoutMs", "contradictionThreshold" });
	ClassifierConfig classifier;
	classifier.backend = r.enumeration("backend", { "distill-llm", "jev" }, "distill-llm");
	classifier.api_key = r.nullable_string("apiKey", true);
	classifier.model = r.nullable_string("model", true);
	classifier.base_url = r.nullable_string("baseUrl", true);
	classifier.timeout_ms = r.integer("timeoutMs", { .ge = 1 }, 10'000);
	classifier.contradiction_threshold = r.number("contradictionThreshold", { .gt = 0, .lt = 1 }, 0.6);
	return classifier;
}

//スキームで始まる (zod の .url() が通す絶対 URL の最低条件)。http(s) 以外や loopback でないものは
//load_config の loopback 検査で落とす
bool has_scheme(std::string_view value) {
	const auto alpha = [](char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); };
	if (value.empty() || !alpha(value[0])) return false;
	std::size_t i = 1;
	while (i < value.size() && (alpha(value[i]) || (value[i] >= '0' && value[i] <= '9') || value[i] == '+' || value[i] == '-' || value[i] == '.')) ++i;
	return i < value.size() && value[i] == ':';
}

std::optional<std::string> url_or_null(ObjectReader& r, std::string_view key) {
	auto value = r.nullable_string(key, false);
	if (value && !has_scheme(*value)) r.issue(key, "Invalid URL");
	return value;
}

SourceConfig parse_sources(const Json* section, std::vector<std::string>& issues) {
	SourceConfig sources;
	if (section == nullptr) return sources;
	ObjectReader r(*section, "sources", issues,
		{ "memoryDir", "sessionLogsDir", "channelArchivesDir", "reviewDir", "claudeProjectsDir", "codexSessionsDir", "memoriaBaseUrl" });
	sources.memory_dir = r.nullable_string("memoryDir", false);
	sources.session_logs_dir = r.nullable_string("sessionLogsDir", false);
	sources.channel_archives_dir = r.nullable_string("channelArchivesDir", false);
	sources.review_dir = r.nullable_string("reviewDir", false);
	sources.claude_projects_dir = r.nullable_string("claudeProjectsDir", false);
	sources.codex_sessions_dir = r.nullable_string("codexSessionsDir", false);
	sources.memoria_base_url = url_or_null(r, "memoriaBaseUrl");
	return sources;
}

NotifyConfig parse_notify(const Json* section, std::vector<std::string>& issues) {
	NotifyConfig notify;
	//節ごとの省略は「通知無効」。節を書いたなら concordiaBaseUrl は必須 (null は可)
	if (section == nullptr) return notify;
	ObjectReader r(*section, "notify", issues, { "concordiaBaseUrl" });
	notify.concordia_base_url = r.nullable_string("concordiaBaseUrl", false);
	return notify;
}

QuestionsConfig parse_questions(const Json* section, std::vector<std::string>& issues) {
	ObjectReader r(or_empty(section), "questions", issues,
		{ "enabled", "maxPerRun", "maxOpen", "lowConfidenceBelow", "retrievalMissBelow", "discordEnabled", "deciderDiscordUserId" });
	QuestionsConfig q;
	q.enabled = r.boolean("enabled", true);
	q.max_per_run = r.integer("maxPerRun", { .ge = 1 }, 5);
	q.max_open = r.integer("maxOpen", { .ge = 1 }, 20);
	q.low_confidence_below = r.number("lowConfidenceBelow", { .gt = 0, .lt = 1 }, 0.5);
	q.retrieval_miss_below = r.number("retrievalMissBelow", { .gt = 0, .lt = 1 }, 0.5);
	q.discord_enabled = r.boolean("discordEnabled", true);
	//判断者を推測して埋めない。未設定 (null) なら Discord からの回答取り込みを行わない
	q.decider_discord_user_id = r.nullable_string("deciderDiscordUserId", true, 64);
	return q;
}

ContradictionConfig parse_contradiction(const Json* section, std::vector<std::string>& issues) {
	ObjectReader r(or_empty(section), "contradiction", issues, { "situationSimilarityMin", "judgmentSimilarityMax" });
	ContradictionConfig c;
	c.situation_similarity_min = r.number("situationSimilarityMin", { .gt = 0, .lt = 1 }, 0.85);
	c.judgment_similarity_max = r.number("judgmentSimilarityMax", { .gt = 0, .lt = 1 }, 0.5);
	return c;
}

QueryLogConfig parse_query_log(const Json* section, std::vector<std::string>& issues) {
	ObjectReader r(or_empty(section), "queryLog", issues, { "enabled", "retentionDays" });
	QueryLogConfig q;
	q.enabled = r.boolean("enabled", true);
	q.retention_days = r.integer("retentionDays", { .ge = 1 }, 30);
	return q;
}

FeedbackConfig parse_feedback(const Json* section, std::vector<std::string>& issues) {
	ObjectReader r(or_empty(section), "feedback", issues, { "minimumPoor", "poorRatio" });
	FeedbackConfig f;
	f.minimum_poor = r.integer("minimumPoor", { .ge = 1 }, 3);
	f.poor_ratio = r.number("poorRatio", { .gt = 0, .le = 1 }, 0.6);
	return f;
}

//backend は "ollama" だけを受ける: 行動ログを claude-cli へ流さない (outcome-lifelog.md §5.1)。ほかの値は ConfigError
OutcomeLifelogConfig parse_outcome_lifelog(const Json* section, const DistillConfig& distill, std::vector<std::string>& issues) {
	ObjectReader r(or_empty(section), "outcome.lifelog", issues, { "enabled", "backend", "model", "maxEvidence", "minSimilarity" });
	OutcomeLifelogConfig l;
	l.enabled = r.boolean("enabled", false);
	(void)r.enumeration("backend", { "ollama" }, "ollama");
	l.model = r.string_or("model", distill.ollama_model);
	l.max_evidence = r.integer("maxEvidence", { .ge = 1, .le = 200 }, 30);
	l.min_similarity = r.number("minSimilarity", { .ge = 0, .lt = 1 }, 0.35);
	return l;
}

OutcomeConfig parse_outcome(const Json* section, const DistillConfig& distill, std::vector<std::string>& issues) {
	ObjectReader r(or_empty(section), "outcome", issues, { "followupEnabled", "followupDelayDays", "followupWindowDays", "maxPerRun", "lifelog" });
	OutcomeConfig o;
	o.followup_enabled = r.boolean("followupEnabled", true);
	o.followup_delay_days = r.integer("followupDelayDays", { .ge = 1, .le = 365 }, 14);
	o.followup_window_days = r.integer("followupWindowDays", { .ge = 1, .le = 365 }, 7);
	o.max_per_run = r.integer("maxPerRun", { .ge = 1, .le = 50 }, 3);
	o.lifelog = parse_outcome_lifelog(r.section("lifelog", true), distill, issues);
	return o;
}

CardGroupCacheConfig parse_card_group_cache(const Json* section, std::vector<std::string>& issues) {
	ObjectReader r(or_empty(section), "cardGroupCache", issues, { "hotThreshold", "maxEntries" });
	CardGroupCacheConfig c;
	c.hot_threshold = r.integer("hotThreshold", { .ge = 1 }, 2);
	c.max_entries = r.integer("maxEntries", { .ge = 1 }, 64);
	return c;
}

//ポートは書かせない (Excubitor catalog から解決する)。port キーは知らないキーとして落ちる
RawElegantiaConfig parse_elegantia(const Json* section, std::vector<std::string>& issues) {
	ObjectReader r(or_empty(section), "elegantia", issues, { "enabled", "catalogPath", "threshold", "timeoutMs", "maxPerRun" });
	RawElegantiaConfig e;
	e.enabled = r.boolean("enabled", false);
	e.catalog_path = r.nullable_string("catalogPath", true);
	e.threshold = r.number("threshold", { .gt = 0, .le = 1 }, 0.7);
	e.timeout_ms = r.integer("timeoutMs", { .ge = 1 }, 10'000);
	e.max_per_run = r.integer("maxPerRun", { .ge = 1, .le = 1'000 }, 50);
	return e;
}

}

ParsedConfig parse_config(const Json& root, const std::string& config_path) {
	std::vector<std::string> issues;
	ObjectReader r(root, "", issues,
		{ "port", "server", "dataDir", "embedding", "distill", "classifier", "sources", "notify", "questions",
		  "contradiction", "queryLog", "feedback", "outcome", "cardGroupCache", "elegantia" });

	ParsedConfig parsed;
	GeniusConfig& c = parsed.config;
	c.port = static_cast<int>(r.integer("port", { .ge = 1, .le = 65'535 }, std::nullopt));
	c.server = parse_server(r.section("server", true), issues);
	c.data_dir = r.required_string("dataDir");
	c.embedding = parse_embedding(r.section("embedding", false), issues);
	c.distill = parse_distill(r.section("distill", false), issues);
	c.classifier = parse_classifier(r.section("classifier", true), issues);
	c.sources = parse_sources(r.section("sources", false), issues);
	c.notify = parse_notify(r.section("notify", true), issues);
	c.questions = parse_questions(r.section("questions", true), issues);
	c.contradiction = parse_contradiction(r.section("contradiction", true), issues);
	c.query_log = parse_query_log(r.section("queryLog", true), issues);
	c.feedback = parse_feedback(r.section("feedback", true), issues);
	c.outcome = parse_outcome(r.section("outcome", true), c.distill, issues);
	c.card_group_cache = parse_card_group_cache(r.section("cardGroupCache", true), issues);
	parsed.elegantia = parse_elegantia(r.section("elegantia", true), issues);

	if (!issues.empty()) {
		std::string detail;
		for (const auto& issue : issues) detail += (detail.empty() ? "" : "\n") + issue;
		throw ConfigError("Invalid config " + config_path + ": " + detail);
	}
	return parsed;
}

}
