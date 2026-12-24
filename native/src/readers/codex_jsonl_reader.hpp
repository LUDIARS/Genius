// Domain: source-readers
#pragma once
//source "codex-jsonl" のリーダ (src/readers/codex-jsonl-reader.ts)
#include "readers/tier_two_jsonl_reader.hpp"

namespace gn::readers {

class CodexJsonlReader : public TierTwoJsonlReader {
public:
	explicit CodexJsonlReader(const std::string& root_directory);
};

}
