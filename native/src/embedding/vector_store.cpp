// Domain: embedding
//@spec clone_vec — ベクトル索引
#include "embedding/vector_store.hpp"

#include "cards/active_card_sql.hpp"
#include "cards/card_row.hpp"
#include "db/savepoint.hpp"
#include "domain/card_schema.hpp"
#include "embedding/vector_codec.hpp"
#include "text/js_string.hpp"

namespace gn::embedding {

VectorStore::VectorStore(lapilli::sqlite::Database& database, int dimension) : database_(database), dimension_(dimension) {
	if (dimension != 1024) throw EmbeddingError("clone_vec schema requires 1024-dimensional embeddings");
}

void VectorStore::insert(const std::string& card_id, const Vector& vector) {
	if (text::js_trim(card_id).empty()) throw EmbeddingError("cardId must not be empty");
	validate_vector(vector, dimension_);
	auto statement = database_.prepare("INSERT INTO clone_vec(card_id, embedding) VALUES (?, ?)");
	statement.bind_all(card_id, encode_vector(vector, dimension_));
	statement.run();
}

void VectorStore::upsert(const std::string& card_id, const Vector& vector) {
	db::Savepoint transaction(database_);
	auto remove_statement = database_.prepare("DELETE FROM clone_vec WHERE card_id = ?");
	remove_statement.bind_all(card_id);
	remove_statement.run();
	insert(card_id, vector);
	transaction.commit();
}

bool VectorStore::remove(const std::string& card_id) {
	auto statement = database_.prepare("DELETE FROM clone_vec WHERE card_id = ?");
	statement.bind_all(card_id);
	return statement.run().changes == 1;
}

void VectorStore::clear() { database_.prepare("DELETE FROM clone_vec").run(); }

std::int64_t VectorStore::count() {
	auto statement = database_.prepare("SELECT count(*) AS count FROM clone_vec");
	const auto count = statement.first([](const lapilli::sqlite::Statement& row) { return row.column_int64(0); });
	if (!count) throw EmbeddingError("Vector count query returned no row");
	return *count;
}

std::vector<VectorMatch> VectorStore::search(const Vector& query, std::int64_t k, const VectorSearchFilters& filters) {
	constexpr std::int64_t max_safe = 9007199254740991LL;
	if (k <= 0 || k > max_safe) throw EmbeddingError("k must be a positive integer");
	validate_vector(query, dimension_, "query embedding");
	if (k > max_safe / 4) throw EmbeddingError("k is too large");
	const std::int64_t candidate_count = k * 4;

	std::vector<std::string> clauses = cards::active_card_conditions("cards");
	std::vector<std::string> filter_values;
	if (filters.domain) {
		clauses.push_back("cards.domain = ?");
		filter_values.push_back(domain::parse_domain(*filters.domain));
	}
	if (filters.visibility) {
		clauses.push_back("cards.visibility = ?");
		filter_values.push_back(domain::parse_visibility(*filters.visibility));
	}
	std::string where;
	for (const auto& clause : clauses) where += (where.empty() ? "" : " AND ") + clause;

	auto statement = database_.prepare(
		"WITH matches AS (\n"
		"  SELECT card_id, distance\n"
		"  FROM clone_vec\n"
		"  WHERE embedding MATCH ? AND k = ?\n"
		")\n"
		"SELECT " + cards::qualified_clone_card_columns("cards") + ", matches.distance AS distance\n"
		"FROM matches\n"
		"JOIN clone_cards AS cards ON cards.id = matches.card_id\n"
		"WHERE " + where + "\n"
		"ORDER BY matches.distance ASC\n"
		"LIMIT ?");
	int index = 0;
	const auto encoded = encode_vector(query, dimension_);
	statement.bind_blob(++index, lapilli::sqlite::BlobView(encoded));
	statement.bind_int64(++index, candidate_count);
	for (const auto& value : filter_values) statement.bind_text(++index, value);
	statement.bind_int64(++index, k);

	std::vector<VectorMatch> matches;
	statement.for_each([&](const lapilli::sqlite::Statement& row) {
		matches.push_back({ cards::map_clone_card_row(row), row.column_double(18) });
	});
	return matches;
}

}
