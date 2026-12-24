// Domain: cards-store
#include "services/pg_distillation_card_gateway.hpp"

#include <cmath>
#include <span>
#include <stdexcept>

#include "cards/active_card_sql.hpp"
#include "cards/card_row.hpp"
#include "cards/pg_card_row.hpp"
#include "embedding/pg_vector_text.hpp"
#include "pg/session.hpp"
#include "pg/values.hpp"

namespace gn::services {

PgDistillationCardGateway::PgDistillationCardGateway(portus::DbPool& pool, embedding::EmbeddingClient& embedder, CardService& cards)
	: pool_(pool), embedder_(embedder), cards_(cards) {}

std::optional<domain::CloneCard> PgDistillationCardGateway::find_by_source_ref(const std::string& source_ref) {
	pg::Session session(pool_);
	const auto rows = session.query("SELECT " + cards::CLONE_CARD_COLUMNS + " FROM clone_cards WHERE source_ref = $1", { source_ref });
	if (rows.empty()) return std::nullopt;
	return cards::map_pg_clone_card_row(rows[0]);
}

std::optional<domain::CloneCard> PgDistillationCardGateway::find_duplicate(const domain::DistilledCard& card, double threshold) {
	if (!std::isfinite(threshold) || threshold < -1 || threshold > 1) {
		throw std::invalid_argument("Duplicate cosine threshold must be between -1 and 1");
	}
	const std::string text = domain::card_embedding_text(card);
	const auto vectors = embedder_.embed(std::span<const std::string>(&text, 1));
	if (vectors.empty()) throw std::runtime_error("Duplicate detector embedder returned no vector");

	pg::Params params;
	params.text(embedding::pgvector_text(vectors.front(), embedder_.dimension())).text(card.domain).text(card.visibility).real(1 - threshold);
	pg::Session session(pool_);
	//<=> は vec_distance_cosine と同じ 1 - cos。距離が同じ 2 枚は id のバイト順 (sqlite-vec は入れた順)
	const auto rows = session.query(
		"SELECT " + cards::qualified_clone_card_columns("cards") + "\n"
		"  FROM clone_vec AS vec\n"
		"  JOIN clone_cards AS cards ON cards.id = vec.card_id\n"
		" WHERE cards.domain = $2\n"
		"   AND cards.visibility = $3\n"
		"   AND " + cards::active_card_clause("cards") + "\n"
		"   AND (vec.embedding <=> $1::vector) < $4\n"
		" ORDER BY vec.embedding <=> $1::vector ASC, cards.id COLLATE \"C\" ASC\n"
		" LIMIT 1",
		params.views());
	if (rows.empty()) return std::nullopt;
	return cards::map_pg_clone_card_row(rows[0]);
}

domain::CloneCard PgDistillationCardGateway::save_checked(const domain::CreateCardInput& input) { return cards_.save_checked_with_embedding(input); }

domain::CloneCard PgDistillationCardGateway::replace_checked(const domain::CreateCardInput& input, const std::string& superseded_card_id) {
	return cards_.replace_checked_with_embedding(input, superseded_card_id);
}

}
