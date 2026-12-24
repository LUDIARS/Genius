// Domain: session-discard
#include "questions/ended_session_question_sweeper.hpp"

#include <algorithm>
#include <iterator>
#include <map>
#include <set>
#include <stdexcept>
#include <utility>

#include "domain/discard.hpp"

namespace gn::questions {
namespace {

constexpr std::int64_t PAGE_SIZE = 200;

//根拠のカードの id (重なりを落とした初出の順)
std::vector<std::string> card_target_ids(const QuestionQueueEntry& question) {
	std::vector<std::string> ids;
	const auto add = [&](const std::string& id) {
		if (std::ranges::find(ids, id) == ids.end()) ids.push_back(id);
	};
	for (const auto& target : question.targets) {
		if (target.kind == "card" || target.kind == "card-context") add(target.id);
		if (target.kind == "card-pair") {
			const auto [left, right] = split_card_pair_id(target.id);
			add(left);
			add(right);
		}
	}
	return ids;
}

}

EndedSessionQuestionSweeper::EndedSessionQuestionSweeper(EndedSessionQuestionSweeperOptions options) : options_(std::move(options)) {
	if (!options_.list_open || !options_.discard || !options_.card_by_id) {
		throw std::invalid_argument("ended-session question sweeper requires list_open, discard and card_by_id");
	}
	if (!options_.warning_sink) options_.warning_sink = log::stderr_warning_sink();
}

QuestionSweepResult EndedSessionQuestionSweeper::sweep() {
	std::vector<QuestionQueueEntry> open;
	for (std::int64_t offset = 0;; offset += PAGE_SIZE) {
		auto page = options_.list_open(PAGE_SIZE, offset);
		const bool last = static_cast<std::int64_t>(page.size()) < PAGE_SIZE;
		std::ranges::move(page, std::back_inserter(open));
		if (last) break;
	}
	//1 回の sweep の中では同じセッションを何度も問い合わせない
	std::map<std::string, sessions::SessionEndState> statuses;
	std::vector<std::string> unknown_reasons;	//初出の順 (TS 版の Set の挿入順)
	const auto note_unknown = [&](std::string reason) {
		if (std::ranges::find(unknown_reasons, reason) == unknown_reasons.end()) unknown_reasons.push_back(std::move(reason));
	};
	const auto all_origins_ended = [&](const std::vector<std::string>& card_ids) {
		for (const auto& card_id : card_ids) {
			const auto card = options_.card_by_id(card_id);
			if (!card) return false;
			const auto session_id = options_.origins.session_id_for_source_ref(card->source_ref);
			if (!session_id) return false;
			auto found = statuses.find(*session_id);
			if (found == statuses.end()) found = statuses.emplace(*session_id, options_.sessions.lookup(*session_id)).first;
			const auto& status = found->second;
			if (status.state == sessions::SESSION_UNKNOWN) note_unknown(status.reason);
			if (status.state != sessions::SESSION_ENDED) return false;
		}
		return true;
	};

	QuestionSweepResult result;
	for (const auto& question : open) {
		const auto card_ids = card_target_ids(question);
		if (card_ids.empty()) continue;
		bool verdict = false;
		try {
			verdict = all_origins_ended(card_ids);
		} catch (const std::exception& error) {
			//transcript が消えた・読めないなど。その質問は確かめられないので残し、理由は出す
			note_unknown(std::string("origin lookup failed: ") + error.what());
		}
		if (!verdict) {
			result.unconfirmed += 1;
			continue;
		}
		if (options_.discard(question.id, std::string(domain::DISCARD_ENDED_SESSION))) result.discarded += 1;
	}
	if (result.discarded > 0) {
		options_.warning_sink("[questions] discarded " + std::to_string(result.discarded) + " open question(s) whose sessions have ended");
	}
	for (const auto& reason : unknown_reasons) {
		options_.warning_sink("[questions] kept open questions; session end not confirmed: " + reason);
	}
	return result;
}

}
