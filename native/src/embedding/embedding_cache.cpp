#include "embedding/embedding_cache.hpp"

#include <portus/crypto.hpp>

#include "db/savepoint.hpp"
#include "embedding/vector_codec.hpp"

namespace gn::embedding {

std::string embedding_text_hash(const std::string& text) { return portus::hex(portus::sha256(text)); }

EmbeddingCache::EmbeddingCache(lapilli::sqlite::Database& database, EmbeddingCacheOptions options)
	: database_(database), clock_(options.clock ? std::move(options.clock) : clock::Clock(clock::now_ms)) {}

std::optional<Vector> EmbeddingCache::get(const std::string& model, int dimension, const std::string& text) {
	auto statement = database_.prepare(
		"SELECT embedding FROM embedding_cache\n"
		"WHERE model = ? AND dim = ? AND format_version = ? AND text_sha256 = ?");
	statement.bind_all(model, static_cast<std::int64_t>(dimension), static_cast<std::int64_t>(EMBEDDING_CACHE_FORMAT_VERSION),
		embedding_text_hash(text));
	const auto blob = statement.first([](const lapilli::sqlite::Statement& row) { return row.column_blob(0); });
	if (!blob) return std::nullopt;
	return decode_vector(*blob, dimension);
}

Vector EmbeddingCache::require(const std::string& model, int dimension, const std::string& text) {
	auto vector = get(model, dimension, text);
	if (!vector) throw EmbeddingError("Embedding cache miss for precomputed text using model " + model);
	return std::move(*vector);
}

void EmbeddingCache::set(const std::string& model, int dimension, const std::string& text, const Vector& vector) {
	const EmbeddingCacheWrite entry{ text, vector };
	set_many(model, dimension, std::span<const EmbeddingCacheWrite>(&entry, 1));
}

void EmbeddingCache::set_many(const std::string& model, int dimension, std::span<const EmbeddingCacheWrite> entries) {
	if (entries.empty()) return;
	for (std::size_t i = 0; i < entries.size(); ++i) validate_vector(entries[i].vector, dimension, "cache write " + std::to_string(i));
	auto statement = database_.prepare(
		"INSERT INTO embedding_cache(\n"
		"  model, dim, format_version, text_sha256, embedding, created_at\n"
		") VALUES (?, ?, ?, ?, ?, ?)\n"
		"ON CONFLICT(model, dim, format_version, text_sha256) DO UPDATE SET\n"
		"  embedding = excluded.embedding,\n"
		"  created_at = excluded.created_at");
	const std::int64_t created_at = clock_();
	db::Savepoint transaction(database_);
	for (const auto& entry : entries) {
		statement.bind_all(model, static_cast<std::int64_t>(dimension), static_cast<std::int64_t>(EMBEDDING_CACHE_FORMAT_VERSION),
			embedding_text_hash(entry.text), encode_vector(entry.vector, dimension), created_at);
		statement.run();
	}
	transaction.commit();
}

}
