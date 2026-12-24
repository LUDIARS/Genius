// Domain: configuration
#pragma once
//genius.config.json を検証・解決したあとの値 (src/config/types.ts の移植)
//  null を取りうる項目は std::optional。既定値は config_schema.cpp が埋める (ここでは持たない)
//  上限の無い整数 (timeoutMs 等) は TS では安全な整数 (2^53 未満) まで取れるので std::int64_t
#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace gn::config {

//取り込み元の名前 → sources の項目名 (SOURCE_CONFIG_KEYS)。並びは TS と同じ
inline constexpr std::array<std::pair<std::string_view, std::string_view>, 7> SOURCE_CONFIG_KEYS{ {
	{ "memory", "memoryDir" },
	{ "session-logs", "sessionLogsDir" },
	{ "channel-archives", "channelArchivesDir" },
	{ "review", "reviewDir" },
	{ "memoria", "memoriaBaseUrl" },
	{ "claude-jsonl", "claudeProjectsDir" },
	{ "codex-jsonl", "codexSessionsDir" },
} };

inline constexpr std::array<std::string_view, 5> TIER_ONE_SOURCES{ "memory", "session-logs", "channel-archives", "review", "memoria" };
inline constexpr std::array<std::string_view, 2> TIER_TWO_SOURCES{ "claude-jsonl", "codex-jsonl" };

struct SourceConfig {
	std::optional<std::string> memory_dir;
	std::optional<std::string> session_logs_dir;
	std::optional<std::string> channel_archives_dir;
	std::optional<std::string> review_dir;
	std::optional<std::string> claude_projects_dir;
	std::optional<std::string> codex_sessions_dir;
	std::optional<std::string> memoria_base_url;

	//SOURCE_CONFIG_KEYS の項目名 (TS の名前 "memoryDir" 等) で引く。知らない名前は std::invalid_argument
	const std::optional<std::string>& by_key(std::string_view key) const;

	bool operator==(const SourceConfig&) const = default;
};

struct EmbeddingConfig {
	std::string base_url;
	std::string model;
	int dim = 1024;	//1024 だけを受ける (検証済み)
	std::optional<std::int64_t> num_gpu;
	std::optional<std::string> keep_alive;	//Ollama の keep_alive ("30m" 等)。null は daemon 既定

	bool operator==(const EmbeddingConfig&) const = default;
};

struct DistillConfig {
	std::string backend;	//"claude-cli" | "ollama"
	std::string model;
	std::string sensitive_check_model;
	std::string ollama_model;

	bool operator==(const DistillConfig&) const = default;
};

//判定バックエンド。distill-llm = ローカル LLM のみ (既定)、jev = 公開安全な判定だけを TypeSafe AI へ送る
struct ClassifierConfig {
	std::string backend;	//"distill-llm" | "jev"
	std::optional<std::string> api_key;	//null なら SDK 側が TYPESAFE_API_KEY を読む
	std::optional<std::string> model;
	std::optional<std::string> base_url;
	std::int64_t timeout_ms = 0;
	double contradiction_threshold = 0;

	bool operator==(const ClassifierConfig&) const = default;
};

struct NotifyConfig {
	std::optional<std::string> concordia_base_url;	//loopback のみ。null = 通知無効 (起動時に 1 行明示する)

	bool operator==(const NotifyConfig&) const = default;
};

struct QuestionsConfig {
	bool enabled = false;
	std::int64_t max_per_run = 0;
	std::int64_t max_open = 0;
	double low_confidence_below = 0;
	double retrieval_miss_below = 0;
	bool discord_enabled = false;
	std::optional<std::string> decider_discord_user_id;	//null = Discord からの回答を取り込まない

	bool operator==(const QuestionsConfig&) const = default;
};

struct ContradictionConfig {
	double situation_similarity_min = 0;
	double judgment_similarity_max = 0;

	bool operator==(const ContradictionConfig&) const = default;
};

struct QueryLogConfig {
	bool enabled = false;
	std::int64_t retention_days = 0;

	bool operator==(const QueryLogConfig&) const = default;
};

struct ServerConfig {
	std::string bind_host;	//既定 127.0.0.1 (このマシンからだけ届く)
	std::vector<std::string> allowed_origins;	//loopback に加えて許す Origin (正規化済み)

	bool operator==(const ServerConfig&) const = default;
};

struct FeedbackConfig {
	std::int64_t minimum_poor = 0;
	double poor_ratio = 0;

	bool operator==(const FeedbackConfig&) const = default;
};

//行動ログからの outcome の案 (spec/feature/outcome-lifelog.md)。C++ 版だけの節で、Node 版の設定の検証は知らないキーとして断る。
//共有の genius.config.json に書くのは Node 版を止めてから
struct OutcomeLifelogConfig {
	bool enabled = false;	//既定は無効 (個人の行動ログを読むので、使うと書いたときだけ)
	std::string model;		//ローカルの Ollama のモデル。省略なら distill.ollamaModel
	std::int64_t max_evidence = 0;
	double min_similarity = 0;

	bool operator==(const OutcomeLifelogConfig&) const = default;
};

struct OutcomeConfig {
	bool followup_enabled = false;
	std::int64_t followup_delay_days = 0;
	std::int64_t followup_window_days = 0;
	std::int64_t max_per_run = 0;
	OutcomeLifelogConfig lifelog{};

	bool operator==(const OutcomeConfig&) const = default;
};

struct CardGroupCacheConfig {
	std::int64_t hot_threshold = 0;
	std::int64_t max_entries = 0;

	bool operator==(const CardGroupCacheConfig&) const = default;
};

//Elegantia 連携。base_url は Excubitor catalog から解決した送り先 (null = 連携無効)
struct ElegantiaConfig {
	std::optional<std::string> base_url;
	std::optional<std::string> catalog_path;
	double threshold = 0;
	std::int64_t timeout_ms = 0;
	std::int64_t max_per_run = 0;

	bool operator==(const ElegantiaConfig&) const = default;
};

struct GeniusConfig {
	int port = 0;
	ServerConfig server;
	std::string data_dir;
	EmbeddingConfig embedding;
	DistillConfig distill;
	ClassifierConfig classifier;
	SourceConfig sources;
	NotifyConfig notify;
	QuestionsConfig questions;
	ContradictionConfig contradiction;
	QueryLogConfig query_log;
	FeedbackConfig feedback;
	OutcomeConfig outcome;
	CardGroupCacheConfig card_group_cache;
	ElegantiaConfig elegantia;
};

struct LoadedGeniusConfig : GeniusConfig {
	std::string config_path;
};

struct ResolvedSource {
	std::string name;
	std::string location;

	bool operator==(const ResolvedSource&) const = default;
};

struct SourceResolution {
	std::vector<ResolvedSource> configured;
	std::vector<std::string> skipped;

	bool operator==(const SourceResolution&) const = default;
};

}
