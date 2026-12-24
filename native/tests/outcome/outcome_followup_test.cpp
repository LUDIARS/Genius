// Domain: judgment-outcome
//test/outcome/outcome-followup.test.ts の移植 (W4a は parseOutcomeReply・followupDueWindow・formatOutcomeFollowupText だけ。
//OutcomeFollowupRelay は Concordia のチャンネルと outcome の repository を移す段で足す)
#include <stdexcept>
#include <string>

#include "check.hpp"
#include "outcome/followup_message.hpp"
#include "outcome/followup_window.hpp"
#include "outcome/outcome_reply.hpp"
#include "text/js_string.hpp"

namespace {

using gn::outcome::OutcomeReply;
using gn::outcome::parse_outcome_reply;

constexpr std::int64_t DAY = 24LL * 60 * 60 * 1'000;

gn::domain::CloneCard base(std::string visibility) {
	gn::domain::CloneCard card;
	card.id = "card-1";
	card.visibility = std::move(visibility);
	card.situation = "secret situation";
	card.judgment = "Ship behind a feature flag";
	card.rationale = "secret rationale";
	card.source_ref = "C:/private/path.md";
	return card;
}

bool contains(const std::string& s, const std::string& needle) { return s.find(needle) != std::string::npos; }

}

GN_TEST("reads 不一致 as a mismatch even though it contains 一致") {
	GN_CHECK(parse_outcome_reply("不一致\n予定より 1 週間遅れた", "card judgment") == (OutcomeReply{ "mismatch", "card judgment", "予定より 1 週間遅れた" }));
}

GN_TEST("takes the result from the first line and an explicit adopted decision") {
	GN_CHECK(parse_outcome_reply("一致: 問題なく出せた\n採用: フラグ付きで出す", "x") == (OutcomeReply{ "match", "フラグ付きで出す", "問題なく出せた" }));
	GN_CHECK_EQ(parse_outcome_reply("MATCH shipped fine", "x")->verdict, std::string("match"));
}

GN_TEST("refuses replies it cannot read instead of guessing") {
	GN_CHECK(!parse_outcome_reply("", "x"));
	GN_CHECK(!parse_outcome_reply("たぶん大丈夫だった", "x"));
	GN_CHECK(!parse_outcome_reply("一致", "x"));
	GN_CHECK(!parse_outcome_reply("一致した気がする", "x"));
}

GN_TEST("covers decisions between delay and delay + window days ago") {
	const std::int64_t now = 100 * DAY;
	GN_CHECK(gn::outcome::followup_due_window(now, 14, 7) == (gn::outcome::FollowupWindow{ 79 * DAY, 86 * DAY }));
	GN_CHECK_THROWS_WITH(gn::outcome::followup_due_window(now, 0, 7), std::out_of_range, "delayDays");
	GN_CHECK_THROWS_WITH(gn::outcome::followup_due_window(now, 14, 0), std::out_of_range, "windowDays");
}

GN_TEST("carries only the card id and, for public cards, the judgment") {
	const std::string text = gn::outcome::format_outcome_followup_text(base("public"), 14);
	GN_CHECK(contains(text, "card-1"));
	GN_CHECK(contains(text, "Ship behind a feature flag"));
	GN_CHECK(contains(text, "14 日"));
	for (const std::string leaked : { "secret", "C:/private" }) GN_CHECK(!contains(text, leaked));
}

GN_TEST("omits the judgment of sensitive cards") {
	const std::string text = gn::outcome::format_outcome_followup_text(base("sensitive"), 14);
	GN_CHECK(!contains(text, "Ship behind a feature flag"));
	GN_CHECK(contains(text, "WebUI"));
}

//--- C++ 版で足したもの ---

GN_TEST("explains each refusal like the TS version") {
	GN_CHECK_EQ(parse_outcome_reply("  \n\t", "x").error(), std::string("empty reply"));
	GN_CHECK_EQ(parse_outcome_reply("たぶん", "x").error(), std::string("the first line must start with 一致 or 不一致"));
	GN_CHECK_EQ(parse_outcome_reply("不一致：", "x").error(), std::string("the actual result is missing"));
	GN_CHECK_EQ(parse_outcome_reply("一致 ok", " ").error(), std::string("the adopted decision is missing"));
	GN_CHECK_EQ(parse_outcome_reply("一致 " + std::string(16'385, 'r'), "x").error(), std::string("outcome text exceeds 16384 characters"));
	//空の 採用: は無視してカードの judgment を使う・全角のコロンと区切りの後の空白
	GN_CHECK(parse_outcome_reply("mismatch、遅れた\r\n採用：  \n採用 ： 別案", "card") == (OutcomeReply{ "mismatch", "別案", "遅れた" }));
}

GN_TEST("rejects a now that is negative or past the safe integer range") {
	GN_CHECK_THROWS_WITH(gn::outcome::followup_due_window(-1, 14, 7), std::out_of_range, "now");
	GN_CHECK_THROWS_WITH(gn::outcome::followup_due_window(9'007'199'254'740'992, 14, 7), std::out_of_range, "now");
}

GN_TEST("flattens whitespace and cuts a long judgment at 600 UTF-16 units") {
	auto card = base("public");
	card.judgment = "  a\n\tb\u3000c  ";
	GN_CHECK(contains(gn::outcome::format_outcome_followup_text(card, 1), "判断: a b c\n"));
	card.judgment = std::string(598, 'x') + "😀z";
	//599 単位目で絵文字の途中になる: JS は片割れのサロゲートを残し、UTF-8 にすると U+FFFD になる
	GN_CHECK(contains(gn::outcome::format_outcome_followup_text(card, 1), "判断: " + std::string(598, 'x') + "\xEF\xBF\xBD…\n"));
}

GN_TEST_MAIN()
