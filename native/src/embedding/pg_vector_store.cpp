// Domain: embedding
//@spec clone_vec — ベクトル索引
#include "embedding/pg_vector_store.hpp"

#include "cards/active_card_sql.hpp"
#include "cards/card_row.hpp"
#include "cards/pg_card_row.hpp"
#include "domain/card_schema.hpp"
#include "embedding/pg_vector_text.hpp"
#include "pg/values.hpp"
#include "text/js_string.hpp"

namespace gn::embedding {

PgVectorStore::PgVectorStore(pg::Session& session, int dimension) : session_(session), dimension_(dimension) {
	if (dimension != 1024) throw EmbeddingError("clone_vec schema requires 1024-dimensional embeddings");
}

void PgVectorStore::insert(const std::string& card_id, const Vector& vector) {
	if (text::js_trim(card_id).empty()) throw EmbeddingError("cardId must not be empty");
	pg::Params params;
	params.text(card_id).text(pgvector_text(vector, dimension_));
	session_.execute("INSERT INTO clone_vec(card_id, embedding) VALUES ($1, $2::vector)", params.views());
}

void PgVectorStore::upsert(const std::string& card_id, const Vector& vector) {
	session_.transaction([&] {
		session_.execute("DELETE FROM clone_vec WHERE card_id = $1", { card_id });
		insert(card_id, vector);
	});
}

bool PgVectorStore::remove(const std::string& card_id) {
	return session_.query("DELETE FROM clone_vec WHERE card_id = $1 RETURNING card_id", { card_id }).size() == 1;
}

void PgVectorStore::clear() { session_.execute("DELETE FROM clone_vec"); }

std::int64_t PgVectorStore::count() {
	const auto rows = session_.query("SELECT count(*) AS count FROM clone_vec");
	if (rows.size() != 1) throw EmbeddingError("Vector count query returned no row");
	return pg::required_int(rows[0], 0, "count");
}

std::vector<VectorMatch> PgVectorStore::search(const Vector& query, std::int64_t k, const VectorSearchFilters& filters) {
	constexpr std::int64_t max_safe = 9007199254740991LL;
	if (k <= 0 || k > max_safe) throw EmbeddingError("k must be a positive integer");
	const std::string query_text = pgvector_text(query, dimension_, "query embedding");
	if (k > max_safe / 4) throw EmbeddingError("k is too large");
	const std::int64_t candidate_count = k * 4;

	pg::Params params;
	params.text(query_text).integer(candidate_count);
	int next = 2;
	std::vector<std::string> clauses = cards::active_card_conditions("cards");
	if (filters.domain) {
		clauses.push_back("cards.domain = $" + std::to_string(++next));
		params.text(domain::parse_domain(*filters.domain));
	}
	if (filters.visibility) {
		clauses.push_back("cards.visibility = $" + std::to_string(++next));
		params.text(domain::parse_visibility(*filters.visibility));
	}
	params.integer(k);
	const std::string limit = "$" + std::to_string(++next);
	std::string where;
	for (const auto& clause : clauses) where += (where.empty() ? "" : " AND ") + clause;

	const auto rows = session_.query(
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
		"ORDER BY matches.distance ASC, matches.card_id COLLATE \"C\" ASC\n"
		"LIMIT " + limit,
		params.views());
	std::vector<VectorMatch> matches;
	matches.reserve(rows.size());
	for (const auto& row : rows) matches.push_back({ cards::map_pg_clone_card_row(row), pg::required_double(row, 18, "distance") });
	return matches;
}

}
