// Domain: active-questioning
#include "questions/contradiction_detector.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <stdexcept>
#include <string>
#include <utility>

#include "domain/category.hpp"
#include "domain/safe_integer.hpp"
#include "embedding/vector_codec.hpp"
#include "questions/card_evidence.hpp"

namespace gn::questions {
namespace {

using domain::CloneCard;
using embedding::Vector;
using VectorsById = std::map<std::string, Vector>;

constexpr std::size_t EMBEDDING_BATCH_SIZE = 64;
constexpr std::size_t NEIGHBOR_COUNT = 5;
constexpr std::size_t NEIGHBOR_PREFETCH = 20;

constexpr const char* CONTRADICTION_INSTRUCTIONS =
	"Decide whether two judgment cards give mutually incompatible instructions for the same situation. "
	"Different aspects or compatible tradeoffs are not contradictions.";
constexpr const char* CRITERIA_TRUE = "The two cards cannot both be followed in the same situation.";
constexpr const char* CRITERIA_FALSE = "The two cards address different aspects, or describe a compatible tradeoff.";

struct ApproximatePair {
	CloneCard left;
	CloneCard right;
	double situation_similarity = 0;
};

void assert_similarity(double value, const char* name) {
	if (!std::isfinite(value) || value <= 0 || value >= 1) throw std::invalid_argument(std::string(name) + " must be between 0 and 1");
}

const Vector& require_vector(const VectorsById& vectors, const std::string& card_id) {
	const auto found = vectors.find(card_id);
	if (found == vectors.end()) throw std::runtime_error("Missing temporary embedding for card " + card_id);
	return found->second;
}

double cosine(const Vector& left, const Vector& right) {
	if (left.size() != right.size() || left.empty()) throw std::runtime_error("Cosine vectors mismatch");
	double dot = 0;
	double left_norm = 0;
	double right_norm = 0;
	for (std::size_t i = 0; i < left.size(); ++i) {
		dot += left[i] * right[i];
		left_norm += left[i] * left[i];
		right_norm += right[i] * right[i];
	}
	if (left_norm == 0 || right_norm == 0) return 0;
	return dot / std::sqrt(left_norm * right_norm);
}

//vec0 と同じく float32 に丸めた値の L2 距離
double float32_l2(const Vector& left, const Vector& right) {
	double sum = 0;
	for (std::size_t i = 0; i < left.size(); ++i) {
		const double d = static_cast<double>(embedding::to_float32(left[i])) - static_cast<double>(embedding::to_float32(right[i]));
		sum += d * d;
	}
	return std::sqrt(sum);
}

template <class TextOf>
VectorsById embed_by_card(embedding::EmbeddingClient& embedder, const std::vector<CloneCard>& cards, TextOf text_of) {
	VectorsById result;
	for (std::size_t start = 0; start < cards.size(); start += EMBEDDING_BATCH_SIZE) {
		const std::size_t end = std::min(cards.size(), start + EMBEDDING_BATCH_SIZE);
		std::vector<std::string> texts;
		for (std::size_t i = start; i < end; ++i) texts.push_back(text_of(cards[i]));
		auto vectors = embedder.embed(texts);
		if (vectors.size() != texts.size()) throw std::runtime_error("Contradiction embedder returned wrong count");
		for (std::size_t i = start; i < end; ++i) {
			result.insert_or_assign(cards[i].id, std::move(vectors[i - start]));
		}
	}
	return result;
}

std::string quadrant_of(const CloneCard& card) { return card.domain + ":" + card.visibility; }

std::vector<ApproximatePair> nearest_pairs(const std::vector<CloneCard>& cards, const VectorsById& vectors, double situation_similarity_min) {
	std::map<std::string, std::vector<const CloneCard*>> quadrants;	//カードは id のバイト順で入る (list_active_cards の並び)
	for (const auto& card : cards) quadrants[quadrant_of(card)].push_back(&card);
	std::map<std::string, ApproximatePair> pairs;
	for (const auto& card : cards) {
		const auto& members = quadrants.at(quadrant_of(card));
		if (members.size() < 2) continue;
		const Vector& own = require_vector(vectors, card.id);
		//近傍の候補: L2 の近い順に min(件数, 21) 件 (自分を含む)。同じ距離は入れた順 (id のバイト順)
		std::vector<std::pair<double, const CloneCard*>> by_distance;
		for (const CloneCard* member : members) by_distance.emplace_back(float32_l2(own, require_vector(vectors, member->id)), member);
		std::ranges::stable_sort(by_distance, {}, &std::pair<double, const CloneCard*>::first);
		by_distance.resize(std::min(by_distance.size(), NEIGHBOR_PREFETCH + 1));

		std::vector<std::pair<double, const CloneCard*>> exact;
		for (const auto& [distance, member] : by_distance) {
			if (member->id == card.id) continue;
			exact.emplace_back(cosine(own, require_vector(vectors, member->id)), member);
		}
		std::ranges::stable_sort(exact, std::greater<>{}, &std::pair<double, const CloneCard*>::first);
		if (exact.size() > NEIGHBOR_COUNT) exact.resize(NEIGHBOR_COUNT);
		for (const auto& [similarity, neighbor] : exact) {
			if (similarity < situation_similarity_min) continue;
			const std::string id = canonical_card_pair_id(card.id, neighbor->id);
			const bool card_first = card.id < neighbor->id;
			auto existing = pairs.find(id);
			if (existing == pairs.end() || similarity > existing->second.situation_similarity) {
				pairs.insert_or_assign(id, ApproximatePair{ card_first ? card : *neighbor, card_first ? *neighbor : card, similarity });
			}
		}
	}
	std::vector<ApproximatePair> out;
	for (auto& [id, pair] : pairs) out.push_back(std::move(pair));
	return out;
}

json::Value pair_evidence(const ContradictionPair& pair) {
	json::Value evidence = json::Value::object();
	evidence.set("left", public_card_evidence(pair.left));
	evidence.set("right", public_card_evidence(pair.right));
	evidence.set("situationSimilarity", json::Value(pair.situation_similarity));
	evidence.set("judgmentSimilarity", json::Value(pair.judgment_similarity));
	return evidence;
}

GapEvidence to_gap(const ContradictionPair& pair, const std::string& pair_id) {
	GapEvidence gap;
	gap.gap_kind = "contradiction";
	gap.domain = pair.left.domain;
	gap.visibility = pair.left.visibility == "sensitive" || pair.right.visibility == "sensitive" ? "sensitive" : "public";
	gap.category = pair.left.category && pair.left.category == pair.right.category ? *pair.left.category : std::string(domain::FALLBACK_CATEGORY);
	gap.primary_target = { "card-pair", pair_id };
	gap.targets = { { "card-pair", pair_id }, { "card-context", pair.left.id }, { "card-context", pair.right.id } };
	gap.prompt_evidence = pair_evidence(pair);
	return gap;
}

class RunningGuard {
public:
	explicit RunningGuard(bool& running) : running_(running) {
		if (running_) throw std::logic_error("Contradiction detection is already running");
		running_ = true;
	}
	~RunningGuard() { running_ = false; }
	RunningGuard(const RunningGuard&) = delete;
	RunningGuard& operator=(const RunningGuard&) = delete;

private:
	bool& running_;
};

}

ContradictionDetector::ContradictionDetector(ContradictionDetectorOptions options) : options_(std::move(options)) {
	assert_similarity(options_.situation_similarity_min, "situationSimilarityMin");
	assert_similarity(options_.judgment_similarity_max, "judgmentSimilarityMax");
	if (!options_.warning_sink) options_.warning_sink = log::stderr_warning_sink();
}

std::vector<GapEvidence> ContradictionDetector::detect(std::int64_t limit) {
	if (!domain::is_positive_safe_integer(limit)) return {};
	const RunningGuard guard(running_);
	const auto cards = options_.gaps.list_active_cards();
	if (cards.size() < 2) return {};
	const auto situation_vectors = embed_by_card(options_.embedder, cards, [](const CloneCard& card) { return card.situation; });
	const auto approximate = nearest_pairs(cards, situation_vectors, options_.situation_similarity_min);
	if (approximate.empty()) return {};

	std::vector<CloneCard> judgment_cards;
	std::map<std::string, bool> seen;
	for (const auto& pair : approximate) {
		for (const CloneCard* card : { &pair.left, &pair.right }) {
			if (seen.emplace(card->id, true).second) judgment_cards.push_back(*card);
		}
	}
	const auto judgment_vectors = embed_by_card(options_.embedder, judgment_cards, [](const CloneCard& card) { return card.judgment; });

	std::vector<ContradictionPair> candidates;
	for (const auto& pair : approximate) {
		const double judgment_similarity = cosine(require_vector(judgment_vectors, pair.left.id), require_vector(judgment_vectors, pair.right.id));
		if (judgment_similarity > options_.judgment_similarity_max) continue;
		candidates.push_back(ContradictionPair{ pair.left, pair.right, pair.situation_similarity, judgment_similarity });
	}
	//situation が近い順 → judgment が遠い順 → 対の id (Node 版は localeCompare。card id は ASCII なのでバイト順で読む)
	std::ranges::stable_sort(candidates, [](const ContradictionPair& a, const ContradictionPair& b) {
		if (a.situation_similarity != b.situation_similarity) return a.situation_similarity > b.situation_similarity;
		if (a.judgment_similarity != b.judgment_similarity) return a.judgment_similarity < b.judgment_similarity;
		return canonical_card_pair_id(a.left.id, a.right.id) < canonical_card_pair_id(b.left.id, b.right.id);
	});

	std::vector<GapEvidence> results;
	for (const auto& pair : candidates) {
		if (static_cast<std::int64_t>(results.size()) >= limit) break;
		const std::string pair_id = canonical_card_pair_id(pair.left.id, pair.right.id);
		if (options_.questions.has_target({ "card-pair", pair_id })) continue;
		if (!is_true_contradiction(pair)) continue;
		results.push_back(to_gap(pair, pair_id));
	}
	return results;
}

bool ContradictionDetector::is_true_contradiction(const ContradictionPair& pair) {
	try {
		classify::NoulRequest request;
		request.purpose = classify::ClassifyPurpose::contradiction_check;
		request.instructions = CONTRADICTION_INSTRUCTIONS;
		request.criteria = classify::NoulCriteria{ CRITERIA_TRUE, CRITERIA_FALSE };
		request.evidence = pair_evidence(pair);
		//public_card_evidence は欄の射影で sensitive を除かない。外の判定へ出せるのは両方が public のときだけ
		request.disclosure = pair.left.visibility == "public" && pair.right.visibility == "public" ? classify::Disclosure::public_
																									   : classify::Disclosure::local_only;
		request.threshold = options_.contradiction_threshold;
		return options_.classifier.noul(request).yes;
	} catch (const std::exception&) {
		options_.warning_sink("[questions] contradiction LLM check failed; candidate skipped");
		return false;
	}
}

}
