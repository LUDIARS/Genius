// Domain: judgment-outcome
//@implements SPEC-GENIUS-OUTCOME-LIFELOG
#include "outcome/lifelog/evidence_filter.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <map>
#include <span>

namespace gn::outcome {
namespace {

constexpr std::size_t EMBED_BATCH = 64;	//Ollama へ 1 回に渡す件数 (30 秒の時間切れに収める)

struct Scored {
	std::size_t index = 0;
	double similarity = 0;
};

}

double cosine_similarity(const embedding::Vector& a, const embedding::Vector& b) {
	if (a.size() != b.size()) throw embedding::EmbeddingError("Cosine similarity needs vectors of the same dimension");
	double dot = 0;
	double norm_a = 0;
	double norm_b = 0;
	for (std::size_t i = 0; i < a.size(); ++i) {
		dot += a[i] * b[i];
		norm_a += a[i] * a[i];
		norm_b += b[i] * b[i];
	}
	if (norm_a <= 0 || norm_b <= 0) return 0;
	return dot / (std::sqrt(norm_a) * std::sqrt(norm_b));
}

std::vector<LifelogEvent> filter_evidence(embedding::EmbeddingClient& embedder, const std::string& card_text, const std::vector<LifelogEvent>& events,
	const EvidenceFilterOptions& options) {
	if (events.empty()) return {};
	//同じ文 (同じサイト・同じ名前のタスクなど) は 1 回だけ埋め込む
	std::vector<std::string> texts{ card_text };
	std::map<std::string, std::size_t> positions;
	std::vector<std::size_t> text_of_event;
	text_of_event.reserve(events.size());
	for (const LifelogEvent& event : events) {
		const auto [found, added] = positions.emplace(event.text, texts.size());
		if (added) texts.push_back(event.text);
		text_of_event.push_back(found->second);
	}

	std::vector<double> similarity(texts.size());
	embedding::Vector card_vector;
	for (std::size_t start = 0; start < texts.size(); start += EMBED_BATCH) {
		const std::size_t count = std::min(EMBED_BATCH, texts.size() - start);
		const std::vector<embedding::Vector> vectors = embedder.embed(std::span<const std::string>(texts).subspan(start, count));
		if (vectors.size() != count) throw embedding::EmbeddingError("Evidence filter embedder returned an unexpected number of vectors");
		if (start == 0) card_vector = vectors.front();
		for (std::size_t i = 0; i < count; ++i) similarity[start + i] = cosine_similarity(card_vector, vectors[i]);
	}

	std::vector<Scored> scored;
	scored.reserve(events.size());
	for (std::size_t i = 0; i < events.size(); ++i) scored.push_back({ .index = i, .similarity = similarity[text_of_event[i]] });
	std::ranges::stable_sort(scored, std::ranges::greater{}, &Scored::similarity);
	if (scored.front().similarity < options.min_similarity) return {};
	if (scored.size() > static_cast<std::size_t>(options.max_evidence)) scored.resize(static_cast<std::size_t>(options.max_evidence));
	std::ranges::sort(scored, {}, &Scored::index);
	std::vector<LifelogEvent> kept;
	kept.reserve(scored.size());
	for (const Scored& item : scored) kept.push_back(events[item.index]);
	return kept;
}

}
