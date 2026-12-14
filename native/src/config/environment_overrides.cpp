#include "config/environment_overrides.hpp"

#include <charconv>
#include <cmath>
#include <optional>
#include <string>
#include <system_error>
#include <utility>

#include "config/errors.hpp"

namespace gn::config {
namespace {

using portus::Json;

std::string trim(std::string_view s) {
	const auto is_space = [](char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v'; };
	while (!s.empty() && is_space(s.front())) s.remove_prefix(1);
	while (!s.empty() && is_space(s.back())) s.remove_suffix(1);
	return std::string(s);
}

//無ければ nullopt。空白だけなら ConfigError。値は前後の空白を落として返す
std::optional<std::string> environment_value(const EnvironmentLookup& environment, std::string_view name) {
	const auto value = environment(std::string(name));
	if (!value) return std::nullopt;
	std::string trimmed = trim(*value);
	if (trimmed.empty()) throw ConfigError(std::string(name) + " must not be empty");
	return trimmed;
}

//^-?\d+$ かつ安全な整数 (|n| <= 2^53 - 1)
double strict_integer(const std::string& value, std::string_view name) {
	const std::size_t digits_from = (!value.empty() && value[0] == '-') ? 1 : 0;
	if (value.size() == digits_from) throw ConfigError(std::string(name) + " must be an integer");
	for (std::size_t i = digits_from; i < value.size(); ++i) {
		if (value[i] < '0' || value[i] > '9') throw ConfigError(std::string(name) + " must be an integer");
	}
	long long parsed = 0;
	const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), parsed);
	constexpr long long max_safe = 9007199254740991LL;
	if (error != std::errc{} || end != value.data() + value.size() || parsed > max_safe || parsed < -max_safe) {
		throw ConfigError(std::string(name) + " must be a safe integer");
	}
	return static_cast<double>(parsed);
}

//Number(value) が 0 < x < 1 の有限値になること。10 進の小数表記だけを読む
//(Number が読む 16 進などは 0 か 1 以上にしかならず、どのみち範囲外)
double strict_fraction(const std::string& value, std::string_view name) {
	std::string_view text = value;
	if (!text.empty() && text.front() == '+') text.remove_prefix(1);
	double parsed = 0;
	const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), parsed, std::chars_format::general);
	const bool whole = error == std::errc{} && end == text.data() + text.size() && !text.empty();
	if (!whole || !std::isfinite(parsed) || parsed <= 0 || parsed >= 1) {
		throw ConfigError(std::string(name) + " must be a number strictly between 0 and 1");
	}
	return parsed;
}

//TS の objectAt: オブジェクトでなければ空オブジェクトに置き換えて、その写しを返す
Json object_at(Json& parent, const std::string& key) {
	const Json* child = parent.find(key);
	if (child == nullptr || !child->is_object()) {
		parent.set(key, Json::object());
		return Json::object();
	}
	return *child;
}

void set_if(Json& target, const char* key, const std::optional<std::string>& value) {
	if (value) target.set(key, Json(*value));
}

void apply_classifier_overrides(Json& classifier, const EnvironmentLookup& environment) {
	const auto& names = CONFIG_ENVIRONMENT_VARIABLES;
	set_if(classifier, "backend", environment_value(environment, names.classifierBackend));
	set_if(classifier, "apiKey", environment_value(environment, names.classifierApiKey));
	set_if(classifier, "model", environment_value(environment, names.classifierModel));
	set_if(classifier, "baseUrl", environment_value(environment, names.classifierBaseUrl));
	if (const auto timeout = environment_value(environment, names.classifierTimeoutMs)) {
		classifier.set("timeoutMs", Json(strict_integer(*timeout, names.classifierTimeoutMs)));
	}
	if (const auto threshold = environment_value(environment, names.classifierContradictionThreshold)) {
		classifier.set("contradictionThreshold", Json(strict_fraction(*threshold, names.classifierContradictionThreshold)));
	}
}

}

Json apply_environment_overrides(const Json& raw, const EnvironmentLookup& environment) {
	const auto& names = CONFIG_ENVIRONMENT_VARIABLES;
	Json result = raw;
	//TS は先頭で embedding / distill / sources を objectAt する (オブジェクトでなければ空に置き換わる)
	Json embedding = object_at(result, "embedding");
	Json distill = object_at(result, "distill");
	Json sources = object_at(result, "sources");

	if (const auto concordia = environment_value(environment, names.notifyConcordiaBaseUrl)) {
		Json notify = object_at(result, "notify");
		notify.set("concordiaBaseUrl", Json(*concordia));
		result.set("notify", std::move(notify));
	}

	if (const auto port = environment_value(environment, names.port)) result.set("port", Json(strict_integer(*port, names.port)));
	if (const auto bind_host = environment_value(environment, names.bindHost)) {
		Json server = object_at(result, "server");
		server.set("bindHost", Json(*bind_host));
		result.set("server", std::move(server));
	}
	if (const auto origins = environment_value(environment, names.allowedOrigins)) {
		//"," で分けて前後の空白を落とす。空の項目はそのまま残し、スキーマ (min(1)) で落とす
		Json list = Json::array();
		std::size_t start = 0;
		for (;;) {
			const std::size_t comma = origins->find(',', start);
			list.push_back(Json(trim(std::string_view(*origins).substr(start, comma == std::string::npos ? std::string::npos : comma - start))));
			if (comma == std::string::npos) break;
			start = comma + 1;
		}
		Json server = object_at(result, "server");
		server.set("allowedOrigins", std::move(list));
		result.set("server", std::move(server));
	}
	set_if(result, "dataDir", environment_value(environment, names.dataDir));

	set_if(embedding, "baseUrl", environment_value(environment, names.embeddingBaseUrl));
	set_if(embedding, "model", environment_value(environment, names.embeddingModel));
	if (const auto dim = environment_value(environment, names.embeddingDim)) {
		embedding.set("dim", Json(strict_integer(*dim, names.embeddingDim)));
	}
	if (const auto num_gpu = environment_value(environment, names.embeddingNumGpu)) {
		embedding.set("numGpu", Json(strict_integer(*num_gpu, names.embeddingNumGpu)));
	}
	set_if(embedding, "keepAlive", environment_value(environment, names.embeddingKeepAlive));

	set_if(distill, "backend", environment_value(environment, names.distillBackend));
	set_if(distill, "model", environment_value(environment, names.distillModel));
	set_if(distill, "sensitiveCheckModel", environment_value(environment, names.sensitiveCheckModel));
	set_if(distill, "ollamaModel", environment_value(environment, names.distillOllamaModel));

	Json classifier = object_at(result, "classifier");
	apply_classifier_overrides(classifier, environment);

	const std::pair<const char*, std::string_view> source_overrides[] = {
		{ "memoryDir", names.memoryDir },
		{ "sessionLogsDir", names.sessionLogsDir },
		{ "channelArchivesDir", names.channelArchivesDir },
		{ "reviewDir", names.reviewDir },
		{ "claudeProjectsDir", names.claudeProjectsDir },
		{ "codexSessionsDir", names.codexSessionsDir },
		{ "memoriaBaseUrl", names.memoriaBaseUrl },
	};
	for (const auto& [key, variable] : source_overrides) set_if(sources, key, environment_value(environment, variable));

	result.set("embedding", std::move(embedding));
	result.set("distill", std::move(distill));
	result.set("sources", std::move(sources));
	result.set("classifier", std::move(classifier));
	return result;
}

}
