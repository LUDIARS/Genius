// Domain: source-readers
#include "readers/claude_jsonl_reader.hpp"

namespace gn::readers {

ClaudeJsonlReader::ClaudeJsonlReader(const std::string& root_directory)
	: TierTwoJsonlReader("claude-jsonl", root_directory, format_claude_transcript_record,
		  [](const std::string& absolute_path) { return probe_claude_concordia_session_id(absolute_path); }) {}

}
