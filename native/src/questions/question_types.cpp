// Domain: active-questioning
#include "questions/question_types.hpp"

#include <stdexcept>

#include "text/js_string.hpp"

namespace gn::questions {

std::string canonical_card_pair_id(std::string_view left_id, std::string_view right_id) {
	std::string left = text::js_trim(left_id);
	std::string right = text::js_trim(right_id);
	//JS の Array.prototype.sort (既定) は UTF-16 の単位で比べる。card id は ASCII (ULID) なのでバイト順と同じ
	if (right < left) std::swap(left, right);
	if (left.empty() || right.empty()) throw std::invalid_argument("card pair ids must not be empty");
	if (left == right) throw std::invalid_argument("card pair ids must be distinct");
	return left + ":" + right;
}

std::pair<std::string, std::string> split_card_pair_id(std::string_view pair_id) {
	const auto colon = pair_id.find(':');
	if (colon == std::string_view::npos || pair_id.find(':', colon + 1) != std::string_view::npos) {
		throw std::runtime_error("Malformed card-pair target id: " + std::string(pair_id));
	}
	std::string left(pair_id.substr(0, colon));
	std::string right(pair_id.substr(colon + 1));
	//空・同じ id は canonical_card_pair_id の std::invalid_argument がそのまま出る (Node 版と同じ)
	if (canonical_card_pair_id(left, right) != pair_id) throw std::runtime_error("Card-pair target id is not canonical: " + std::string(pair_id));
	return { std::move(left), std::move(right) };
}

}
