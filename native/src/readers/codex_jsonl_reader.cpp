// Domain: source-readers
#include "readers/codex_jsonl_reader.hpp"

namespace gn::readers {

//codex の transcript には Concordia session id の手掛かりが無い
CodexJsonlReader::CodexJsonlReader(const std::string& root_directory)
	: TierTwoJsonlReader("codex-jsonl", root_directory, format_codex_transcript_record) {}

}
