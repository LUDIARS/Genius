// Domain: query-retrieval
#include "services/pg_query_vector_port.hpp"

#include <stdexcept>
#include <string>

#include "cards/active_card_sql.hpp"
#include "cards/card_row.hpp"
#include "cards/pg_card_row.hpp"
#include "domain/card_schema.hpp"
#include "embedding/pg_vector_text.hpp"
#include "pg/session.hpp"
#include "pg/values.hpp"
#include "text/js_string.hpp"

namespace gn::services {

PgQueryVectorPort::PgQueryVectorPort(portus::DbPool& pool, int dimension) : pool_(pool), dimension_(dimension) {}

std::vector<query::VectorCandidate> PgQueryVectorPort::search(const embedding::Vector& vector, const query::VectorSearchOptions& options) {
	const std::string query_text = embedding::pgvector_text(vector, dimension_, "query vector");
	if (options.limit <= 0) throw std::invalid_argument("Query candidate limit must be a positive integer");

	pg::Params params;
	params.text(query_text).integer(options.limit);
	int next = 2;
	std::string where = cards::active_card_clause("cards");
	const auto add = [&](const std::string& before, const std::string& after) { where += " AND " + before + "$" + std::to_string(++next) + after; };
	if (options.domain) {
		add("cards.domain = ", "");
		params.text(domain::parse_domain(*options.domain));
	}
	if (options.visibility) {
		add("cards.visibility = ", "");
		params.text(domain::parse_visibility(*options.visibility));
	}
	if (options.categories) {
		if (options.categories->empty()) throw std::invalid_argument("Query categories filter must not be empty");
		for (const auto& category : *options.categories) {
			if (text::js_trim(category).empty()) throw std::invalid_argument("Query category must not be empty");
		}
		add("cards.category = ANY(", "::text[])");
		params.text_array(*options.categories);
	}

	pg::Session session(pool_);
	const auto rows = session.query(
		"WITH matches AS (\n"
		"  SELECT card_id, embedding <-> $1::vector AS distance\n"
		"  FROM clone_vec\n"
		"  ORDER BY distance ASC, card_id COLLATE \"C\" ASC\n"
		"  LIMIT $2\n"
		")\n"
		"SELECT " + cards::qualified_clone_card_columns("cards") + ", matches.distance AS distance\n"
		"FROM matches\n"
		"JOIN clone_cards AS cards ON cards.id = matches.card_id\n"
		"WHERE " + where + "\n"
		"ORDER BY matches.distance ASC, matches.card_id COLLATE \"C\" ASC",
		params.views());
	std::vector<query::VectorCandidate> candidates;
	candidates.reserve(rows.size());
	for (const auto& row : rows) candidates.push_back({ cards::map_pg_clone_card_row(row), pg::required_double(row, 18, "distance") });
	return candidates;
}

}
