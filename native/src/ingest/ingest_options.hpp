// Domain: ingest-pipeline
#pragma once
//ingest の options の検査と既定 (src/ingest/ingest-service.ts の normalizeOptions)
#include <array>
#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "ingest/ingest_types.hpp"

namespace gn::ingest {

inline constexpr std::array<std::string_view, 5> TIER_ONE_SOURCES = { "memory", "session-logs", "channel-archives", "review", "memoria" };
inline constexpr std::array<std::string_view, 2> TIER_TWO_SOURCES = { "claude-jsonl", "codex-jsonl" };

bool is_tier_one_source(std::string_view source);
bool is_tier_two_source(std::string_view source);

//呼び出し側の指定の誤り (HTTP なら 400)
class IngestValidationError : public std::runtime_error {
public:
	using std::runtime_error::runtime_error;
};

//頼んだ source の設定が無く、allow_missing も無い
class IngestSourceMissingError : public IngestValidationError {
public:
	using IngestValidationError::IngestValidationError;
};

//頼んだ source を、まだ終わっていない run が使っている。頼み方は正しく、その run が終われば通る (HTTP では 409)
class IngestSourceBusyError : public std::runtime_error {
public:
	using std::runtime_error::runtime_error;
};

struct NormalizedIngestOptions {
	std::vector<std::string> sources;	//重なりを落とした指定の順。無ければ Tier 1 (tier2 なら Tier 2 も)
	bool tier2 = false;
	std::optional<std::int64_t> budget_files;	//無ければ上限なし (Tier 2 のリーダは未読を全部読む)
	bool allow_missing = false;
	bool retry_failed = false;

	bool operator==(const NormalizedIngestOptions&) const = default;
};

//指定の誤りは IngestValidationError。budget_files の既定は入れない (全部のつもりで上限がかかる黙ったフォールバックになる)
NormalizedIngestOptions normalize_ingest_options(const IngestOptions& options);

}
