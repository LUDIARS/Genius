// Domain: session-discard
#include "ingest/unanswered_tail.hpp"

#include <memory>
#include <string>
#include <string_view>
#include <utility>

namespace gn::ingest {
namespace {

//  /```ask[ \t]*\r?\n/ を含むか
bool has_ask_marker(std::string_view turn) {
	constexpr std::string_view fence = "```ask";
	std::size_t at = turn.find(fence);
	while (at != std::string_view::npos) {
		std::size_t i = at + fence.size();
		while (i < turn.size() && (turn[i] == ' ' || turn[i] == '\t')) ++i;
		if (i < turn.size() && turn[i] == '\r') ++i;
		if (i < turn.size() && turn[i] == '\n') return true;
		at = turn.find(fence, at + 1);
	}
	return false;
}

//文字列の content は 1 turn として扱う (Tier 1 の Markdown は turn の構造を持たない)
class SingleTurn : public readers::ContentStream {
public:
	explicit SingleTurn(std::string text) : text_(std::move(text)) {}
	std::optional<std::string> next() override {
		if (done_) return std::nullopt;
		done_ = true;
		return std::move(text_);
	}

private:
	std::string text_;
	bool done_ = false;
};

std::unique_ptr<readers::ContentStream> open_turns(const readers::SourceDocumentContent& content) {
	if (const auto* text = std::get_if<std::string>(&content)) return std::make_unique<SingleTurn>(*text);
	return std::get<readers::ContentStreamFactory>(content)();
}

class SlicedTurns : public readers::ContentStream {
public:
	SlicedTurns(std::unique_ptr<readers::ContentStream> inner, std::size_t start, std::size_t end)
		: inner_(std::move(inner)), start_(start), end_(end) {}
	std::optional<std::string> next() override {
		while (index_ < end_) {
			std::optional<std::string> turn = inner_->next();
			if (!turn) return std::nullopt;
			const std::size_t index = index_++;
			if (index >= start_) return turn;
		}
		return std::nullopt;
	}

private:
	std::unique_ptr<readers::ContentStream> inner_;
	std::size_t start_;
	std::size_t end_;
	std::size_t index_ = 0;
};

}

std::optional<UnansweredTail> find_unanswered_tail(const readers::SourceDocumentContent& content) {
	const std::unique_ptr<readers::ContentStream> turns = open_turns(content);
	std::size_t index = 0;
	std::optional<std::size_t> last_user_turn_index;
	bool tail_has_ask = false;
	while (std::optional<std::string> turn = turns->next()) {
		if (turn->starts_with("[user]")) {
			last_user_turn_index = index;
			tail_has_ask = false;
		} else if (turn->starts_with("[assistant]") && has_ask_marker(*turn)) {
			tail_has_ask = true;
		}
		++index;
	}
	if (!tail_has_ask) return std::nullopt;
	return UnansweredTail{ last_user_turn_index, index };
}

readers::SourceDocumentContent slice_turns(const readers::SourceDocumentContent& content, std::size_t start, std::size_t end) {
	return readers::ContentStreamFactory([content, start, end]() -> std::unique_ptr<readers::ContentStream> {
		return std::make_unique<SlicedTurns>(open_turns(content), start, end);
	});
}

}
