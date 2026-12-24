// Domain: configuration
#pragma once
//文書化された環境変数で genius.config.json の値を上書きする (src/config/load-config.ts の
//applyEnvironmentOverrides の移植)。上書きは検証の前に行い、上書き後の値もスキーマで検証する
//  空 (空白だけ) の変数は ConfigError。整数・割合は厳密に読み、読めなければ ConfigError (既定値に戻さない)
#include <string_view>

#include <portus/json.hpp>

#include "config/environment.hpp"

namespace gn::config {

//CONFIG_ENVIRONMENT_VARIABLES (名前は TS と同じ)
struct ConfigEnvironmentVariables {
	std::string_view port = "GENIUS_PORT";
	std::string_view bindHost = "GENIUS_BIND_HOST";
	std::string_view allowedOrigins = "GENIUS_ALLOWED_ORIGINS";
	std::string_view dataDir = "GENIUS_DATA_DIR";
	std::string_view embeddingBaseUrl = "GENIUS_EMBEDDING_BASE_URL";
	std::string_view embeddingModel = "GENIUS_EMBEDDING_MODEL";
	std::string_view embeddingDim = "GENIUS_EMBEDDING_DIM";
	std::string_view embeddingNumGpu = "GENIUS_EMBEDDING_NUM_GPU";
	std::string_view embeddingKeepAlive = "GENIUS_EMBEDDING_KEEP_ALIVE";
	std::string_view distillBackend = "GENIUS_DISTILL_BACKEND";
	std::string_view distillModel = "GENIUS_DISTILL_MODEL";
	std::string_view sensitiveCheckModel = "GENIUS_DISTILL_SENSITIVE_CHECK_MODEL";
	std::string_view distillOllamaModel = "GENIUS_DISTILL_OLLAMA_MODEL";
	std::string_view classifierBackend = "GENIUS_CLASSIFIER_BACKEND";
	std::string_view classifierApiKey = "GENIUS_CLASSIFIER_API_KEY";
	std::string_view classifierModel = "GENIUS_CLASSIFIER_MODEL";
	std::string_view classifierBaseUrl = "GENIUS_CLASSIFIER_BASE_URL";
	std::string_view classifierTimeoutMs = "GENIUS_CLASSIFIER_TIMEOUT_MS";
	std::string_view classifierContradictionThreshold = "GENIUS_CLASSIFIER_CONTRADICTION_THRESHOLD";
	std::string_view memoryDir = "GENIUS_SOURCE_MEMORY_DIR";
	std::string_view sessionLogsDir = "GENIUS_SOURCE_SESSION_LOGS_DIR";
	std::string_view channelArchivesDir = "GENIUS_SOURCE_CHANNEL_ARCHIVES_DIR";
	std::string_view reviewDir = "GENIUS_SOURCE_REVIEW_DIR";
	std::string_view claudeProjectsDir = "GENIUS_SOURCE_CLAUDE_PROJECTS_DIR";
	std::string_view codexSessionsDir = "GENIUS_SOURCE_CODEX_SESSIONS_DIR";
	std::string_view memoriaBaseUrl = "GENIUS_SOURCE_MEMORIA_BASE_URL";
	std::string_view notifyConcordiaBaseUrl = "GENIUS_NOTIFY_CONCORDIA_BASE_URL";
};
inline constexpr ConfigEnvironmentVariables CONFIG_ENVIRONMENT_VARIABLES{};

//raw の写しに上書きを当てて返す。TS と同じく embedding / distill / sources / classifier は
//オブジェクトでなければ空オブジェクトに置き換える (上書きの有無に関わらず)
portus::Json apply_environment_overrides(const portus::Json& raw, const EnvironmentLookup& environment);

}
