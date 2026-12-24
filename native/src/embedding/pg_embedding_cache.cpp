// Domain: embedding
#include "embedding/pg_embedding_cache.hpp"

#include <utility>

#include "embedding/vector_codec.hpp"
#include "pg/values.hpp"

namespace gn::embedding {
namespace {

std::string to_hex(const std::vector<std::uint8_t>& bytes) {
	constexpr char digits[] = "0123456789abcdef";
	std::string out;
	out.reserve(bytes.size() * 2);
	for (const auto byte : bytes) {
		out += digits[byte >> 4];
		out += digits[byte & 0x0F];
	}
	return out;
}

std::vector<std::uint8_t> from_hex(const std::string& hex) {
	const auto nibble = [](char c) -> int {
		if (c >= '0' && c <= '9') return c - '0';
		if (c >= 'a' && c <= 'f') return c - 'a' + 10;
		return -1;
	};
	if (hex.size() % 2 != 0) throw EmbeddingError("Cached embedding hex has an odd length");
	std::vector<std::uint8_t> bytes(hex.size() / 2);
	for (std::size_t i = 0; i < bytes.size(); ++i) {
		const int high = nibble(hex[2 * i]);
		const int low = nibble(hex[2 * i + 1]);
		if (high < 0 || low < 0) throw EmbeddingError("Cached embedding hex is malformed");
		bytes[i] = static_cast<std::uint8_t>(high * 16 + low);
	}
	return bytes;
}

}

PgEmbeddingCache::PgEmbeddingCache(pg::Session& session, EmbeddingCacheOptions options)
	: session_(session), clock_(options.clock ? std::move(options.clock) : clock::Clock(clock::now_ms)) {}

std::optional<Vector> PgEmbeddingCache::get(const std::string& model, int dimension, const std::string& text) {
	pg::Params params;
	params.text(model).integer(dimension).integer(EMBEDDING_CACHE_FORMAT_VERSION).text(embedding_text_hash(text));
	//bytea の出力の形式 (bytea_output) に依らないよう、16 進の文字列にして受ける
	const auto rows = session_.query(
		"SELECT encode(embedding, 'hex') FROM embedding_cache\n"
		"WHERE model = $1 AND dim = $2 AND format_version = $3 AND text_sha256 = $4",
		params.views());
	if (rows.empty()) return std::nullopt;
	return decode_vector(from_hex(pg::required_text(rows[0], 0, "embedding")), dimension);
}

void PgEmbeddingCache::set_many(const std::string& model, int dimension, std::span<const EmbeddingCacheWrite> entries) {
	if (entries.empty()) return;
	for (std::size_t i = 0; i < entries.size(); ++i) validate_vector(entries[i].vector, dimension, "cache write " + std::to_string(i));
	const std::int64_t created_at = clock_();
	session_.transaction([&] {
		for (const auto& entry : entries) {
			const auto encoded = encode_vector(entry.vector, dimension);
			pg::Params params;
			params.text(model).integer(dimension).integer(EMBEDDING_CACHE_FORMAT_VERSION).text(embedding_text_hash(entry.text))
				.text(to_hex(encoded)).integer(created_at);
			session_.execute(
				"INSERT INTO embedding_cache(\n"
				"  model, dim, format_version, text_sha256, embedding, created_at\n"
				") VALUES ($1, $2, $3, $4, decode($5, 'hex'), $6)\n"
				"ON CONFLICT(model, dim, format_version, text_sha256) DO UPDATE SET\n"
				"  embedding = excluded.embedding,\n"
				"  created_at = excluded.created_at",
				params.views());
		}
	});
}

}
