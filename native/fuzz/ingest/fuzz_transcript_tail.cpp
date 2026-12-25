// Domain: session-discard
//@spec SPEC-GENIUS-NATIVE-FUZZ
//会話の turn の列 (1 行の "---" で区切る) の末尾の、答えの無い判断
#include <memory>
#include <vector>

#include "fuzz_support.hpp"
#include "ingest/unanswered_tail.hpp"

namespace {

class Turns final : public gn::readers::ContentStream {
public:
	explicit Turns(std::vector<std::string> turns) : turns_(std::move(turns)) {}
	std::optional<std::string> next() override { return at_ < turns_.size() ? std::optional(turns_[at_++]) : std::nullopt; }

private:
	std::vector<std::string> turns_;
	std::size_t at_ = 0;
};

}

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
	using namespace gn;
	const std::string input = fuzz::text_of(data, size);
	std::vector<std::string> turns(1);
	for (std::string_view rest = input; !rest.empty();) {
		const std::string_view line = fuzz::take_line(rest);
		if (line == "---") turns.emplace_back();
		else turns.back() += std::string(line) + "\n";
	}
	const readers::SourceDocumentContent content = readers::ContentStreamFactory([turns] { return std::make_unique<Turns>(turns); });
	const auto tail = ingest::find_unanswered_tail(content);
	static_cast<void>(ingest::find_unanswered_tail(input));
	if (!tail) return 0;
	fuzz::require(tail->turn_count == turns.size(), "every turn is counted");
	const std::size_t start = tail->last_user_turn_index ? *tail->last_user_turn_index + 1 : 0;
	fuzz::require(start < tail->turn_count, "the tail is not empty");
	const auto sliced = std::get<readers::ContentStreamFactory>(ingest::slice_turns(content, start, tail->turn_count))();
	for (std::size_t i = start; i < turns.size(); ++i) fuzz::require(sliced->next() == turns[i], "the tail has the turns after the last user turn");
	fuzz::require(!sliced->next(), "the tail ends with the transcript");
	return 0;
}
