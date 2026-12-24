// Domain: source-readers
#pragma once
//source "claude-jsonl" のリーダ (src/readers/claude-jsonl-reader.ts)
#include "readers/tier_two_jsonl_reader.hpp"

namespace gn::readers {

class ClaudeJsonlReader : public TierTwoJsonlReader {
public:
	explicit ClaudeJsonlReader(const std::string& root_directory);
};

}
