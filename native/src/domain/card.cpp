// Domain: cards-store
#include "domain/card.hpp"

namespace gn::domain {

std::string card_embedding_text(const DistilledCard& card) {
	return card.situation + "\n" + card.judgment + "\n" + card.rationale;
}

}
