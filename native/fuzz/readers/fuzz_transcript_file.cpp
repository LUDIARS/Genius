// Domain: source-readers
//@spec SPEC-GENIUS-NATIVE-FUZZ
//Claude Code と Codex の transcript のファイル (JSONL)
#include <vector>

#include "fuzz_support.hpp"
#include "readers/claude_session_origin.hpp"
#include "readers/jsonl_transcript.hpp"
#include "readers/reader_error.hpp"
#include "temp_dir.hpp"

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
	using namespace gn;
	static const test::TempDir directory;
	const std::string path = directory.file("transcript.jsonl");
	fuzz::write_file(path, fuzz::bytes_of(data, size));

	for (const auto formatter : { readers::format_claude_transcript_record, readers::format_codex_transcript_record }) {
		const auto open = readers::create_replayable_jsonl_transcript("claude-jsonl", "transcript.jsonl", path, formatter);
		const auto read = [&](std::vector<std::string>& turns) {
			return fuzz::refuses<readers::SourceReaderError>([&] {
				const auto stream = open();
				while (auto turn = stream->next()) turns.push_back(std::move(*turn));
			});
		};
		std::vector<std::string> first;
		std::vector<std::string> second;
		fuzz::require(read(first) == read(second) && first == second, "a transcript is read the same twice");
		for (const std::string& turn : first) fuzz::require(turn.starts_with('[') && turn.ends_with('\n'), "a turn has a role and an end");
	}
	const auto session = readers::probe_claude_concordia_session_id(path);
	fuzz::require(!session || (session->starts_with("lictor-") && session->size() == 43), "a session id is lictor-<uuid>");
	return 0;
}
