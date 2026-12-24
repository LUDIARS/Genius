// Domain: session-discard
//test/ingest/ended-session-discard.test.ts の移植 (W4a は findUnansweredTail だけ。取り込みと Concordia の部分は
//ingest のサービスを移す段で足す)
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "check.hpp"
#include "ingest/unanswered_tail.hpp"

namespace {

using gn::ingest::UnansweredTail;
using gn::ingest::find_unanswered_tail;

const std::string ASK_TEXT = "どちらにしますか?\n```ask\n{\"question\":\"A か B か\",\"options\":[{\"label\":\"A\"},{\"label\":\"B\"}]}\n```";

class Turns : public gn::readers::ContentStream {
public:
	explicit Turns(std::vector<std::string> turns) : turns_(std::move(turns)) {}
	std::optional<std::string> next() override {
		if (index_ >= turns_.size()) return std::nullopt;
		return turns_[index_++];
	}

private:
	std::vector<std::string> turns_;
	std::size_t index_ = 0;
};

gn::readers::SourceDocumentContent stream(std::vector<std::string> turns) {
	return gn::readers::ContentStreamFactory([turns]() { return std::make_unique<Turns>(turns); });
}

std::vector<std::string> drain(const gn::readers::SourceDocumentContent& content) {
	std::vector<std::string> out;
	auto turns = std::get<gn::readers::ContentStreamFactory>(content)();
	while (auto turn = turns->next()) out.push_back(*turn);
	return out;
}

}

GN_TEST("only counts an ask after the last user turn") {
	GN_CHECK(!find_unanswered_tail(stream({ "[user]\nq\n", "[assistant]\nplain\n" })));
	GN_CHECK(find_unanswered_tail(stream({ "[user]\nq\n", "[assistant]\n" + ASK_TEXT + "\n" })) == (UnansweredTail{ 0, 2 }));
	GN_CHECK(!find_unanswered_tail(stream({ "[assistant]\n" + ASK_TEXT + "\n", "[user]\nA\n" })));
}

//--- C++ 版で足したもの ---

GN_TEST("reports no user turn as null and reads a plain string as one turn") {
	GN_CHECK(find_unanswered_tail(stream({ "[assistant]\n" + ASK_TEXT + "\n" })) == (UnansweredTail{ std::nullopt, 1 }));
	GN_CHECK(find_unanswered_tail(gn::readers::SourceDocumentContent(std::string("[assistant]\n") + ASK_TEXT)) == (UnansweredTail{ std::nullopt, 1 }));
	//フェンスの後ろに改行が無い ask は数えない (```ask[ \t]*\r?\n)
	GN_CHECK(!find_unanswered_tail(stream({ "[assistant]\n```ask {}" })));
	GN_CHECK(find_unanswered_tail(stream({ "[assistant]\n```ask \t\r\n{}" })).has_value());
}

GN_TEST("slices turns and replays the slice every time it is read") {
	const auto content = stream({ "a", "b", "c", "d" });
	const auto slice = gn::ingest::slice_turns(content, 1, 3);
	GN_CHECK(drain(slice) == (std::vector<std::string>{ "b", "c" }));
	GN_CHECK(drain(slice) == (std::vector<std::string>{ "b", "c" }));
	GN_CHECK(drain(gn::ingest::slice_turns(gn::readers::SourceDocumentContent(std::string("only")), 0, 1)) == (std::vector<std::string>{ "only" }));
}

GN_TEST_MAIN()
