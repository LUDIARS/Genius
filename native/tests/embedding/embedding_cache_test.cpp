//test/embedding-client.test.ts のうち埋め込みの記憶の 2 ケースの移植 (ケース名は TS と同じ)
//Ollama のクライアントのケースは W3 で移す
#include <cmath>
#include <limits>
#include <string>
#include <vector>

#include "check.hpp"
#include "embedding/cached_embedding_client.hpp"
#include "embedding/embedding_cache.hpp"
#include "embedding/vector_codec.hpp"
#include "migrated_db.hpp"

using gn::embedding::CachedEmbeddingClient;
using gn::embedding::EmbeddingCache;
using gn::embedding::EmbeddingError;
using gn::embedding::Vector;

namespace {

class FakeClient : public gn::embedding::EmbeddingClient {
public:
	FakeClient(std::string model, std::function<Vector(const std::string&)> make) : model_(std::move(model)), make_(std::move(make)) {}
	const std::string& model() const override { return model_; }
	int dimension() const override { return 2; }
	void assert_ready() override {}
	std::vector<Vector> embed(std::span<const std::string> texts) override {
		calls.emplace_back(texts.begin(), texts.end());
		std::vector<Vector> out;
		for (const auto& text : texts) out.push_back(make_(text));
		return out;
	}
	std::vector<std::vector<std::string>> calls;

private:
	std::string model_;
	std::function<Vector(const std::string&)> make_;
};

}

GN_TEST("caches per text, deduplicates misses, preserves order, and isolates models") {
	auto database = gn::test::migrated_database();
	EmbeddingCache cache(database, { [] { return std::int64_t{ 100 }; } });
	FakeClient inner("model-a", [](const std::string& text) { return text == "alpha" ? Vector{ 1, 0 } : Vector{ 0, 1 }; });
	CachedEmbeddingClient client(inner, cache);

	const std::vector<std::string> first{ "alpha", "beta", "alpha" };
	GN_CHECK((client.embed(first) == std::vector<Vector>{ { 1, 0 }, { 0, 1 }, { 1, 0 } }));
	const std::vector<std::string> second{ "beta", "alpha" };
	client.embed(second);
	GN_CHECK((inner.calls == std::vector<std::vector<std::string>>{ { "alpha", "beta" } }));

	FakeClient other("model-b", [](const std::string&) { return Vector{ 0.5, 0.5 }; });
	CachedEmbeddingClient other_model(other, cache);
	const std::vector<std::string> alpha{ "alpha" };
	other_model.embed(alpha);
	GN_CHECK((other.calls == std::vector<std::vector<std::string>>{ { "alpha" } }));
}

GN_TEST("fails on corrupt cache data instead of silently recomputing") {
	auto database = gn::test::migrated_database();
	auto statement = database.prepare(
		"INSERT INTO embedding_cache(model, dim, format_version, text_sha256, embedding, created_at) VALUES (?, ?, ?, ?, ?, ?)");
	statement.bind_all(std::string("model-a"), 2, 1, std::string("8ed3f6ad685b959ead7022518e1af76cd816f8e8ec7ccdda1ed4018e8f2223f8"),
		std::vector<std::uint8_t>{ 1 }, 1);
	statement.run();
	EmbeddingCache cache(database);
	GN_CHECK_THROWS_WITH(cache.get("model-a", 2, "alpha"), EmbeddingError, "byte length mismatch");
}

//--- C++ 版で足したケース ---

GN_TEST("hashes text with SHA-256 like the Node build") {
	//TS のテストが使う "alpha" の SHA-256 と同じ値
	GN_CHECK_EQ(gn::embedding::embedding_text_hash("alpha"), std::string("8ed3f6ad685b959ead7022518e1af76cd816f8e8ec7ccdda1ed4018e8f2223f8"));
}

GN_TEST("encodes float32 little-endian and maps out-of-range values to infinity like writeFloatLE") {
	const auto bytes = gn::embedding::encode_vector({ 1.0, -2.5 }, 2);
	GN_CHECK((bytes == std::vector<std::uint8_t>{ 0x00, 0x00, 0x80, 0x3F, 0x00, 0x00, 0x20, 0xC0 }));
	GN_CHECK((gn::embedding::decode_vector(bytes, 2) == Vector{ 1.0, -2.5 }));
	//float の範囲を超える有限の double は ±Infinity として保存され、読むときに有限でないとして落ちる
	const auto huge = gn::embedding::encode_vector({ 1e300, -1e300 }, 2);
	GN_CHECK((huge == std::vector<std::uint8_t>{ 0x00, 0x00, 0x80, 0x7F, 0x00, 0x00, 0x80, 0xFF }));
	GN_CHECK_THROWS_WITH(gn::embedding::decode_vector(huge, 2), EmbeddingError, "cached embedding[0] must be a finite number");
	//FLT_MAX をわずかに超える値は FLT_MAX へ丸まる
	const double just_above = static_cast<double>(std::numeric_limits<float>::max()) * (1 + 1e-9);
	GN_CHECK_EQ(gn::embedding::decode_vector(gn::embedding::encode_vector({ just_above, 0 }, 2), 2)[0],
		static_cast<double>(std::numeric_limits<float>::max()));
}

GN_TEST("rejects a client that returns the wrong number of vectors") {
	auto database = gn::test::migrated_database();
	EmbeddingCache cache(database);
	class Short : public FakeClient {
	public:
		Short() : FakeClient("m", [](const std::string&) { return Vector{ 0, 1 }; }) {}
		std::vector<Vector> embed(std::span<const std::string>) override { return {}; }
	} inner;
	CachedEmbeddingClient client(inner, cache);
	const std::vector<std::string> texts{ "a" };
	GN_CHECK_THROWS_WITH(client.embed(texts), EmbeddingError, "returned 0 vectors for 1 cache misses");
}

GN_TEST_MAIN()
