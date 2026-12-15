//test/embedding-client.test.ts のうち埋め込みの記憶のケース (ケース名は TS と同じ)。SQLite 版と PostgreSQL 版が同じケースを通す。
//読み込む側が先に Fixture を定義する: cache(options)・insert_raw_entry(model, dim, version, sha256, bytes, created_at)・
//raw_entry_bytes(model, dim, text)
#include <functional>
#include <string>
#include <vector>

#include "check.hpp"
#include "embedding/cached_embedding_client.hpp"
#include "embedding/embedding_cache_store.hpp"

using gn::embedding::CachedEmbeddingClient;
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
	Fixture f;
	auto cache = f.cache({ [] { return std::int64_t{ 100 }; } });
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
	Fixture f;
	f.insert_raw_entry("model-a", 2, 1, "8ed3f6ad685b959ead7022518e1af76cd816f8e8ec7ccdda1ed4018e8f2223f8", { 1 }, 1);
	auto cache = f.cache({});
	GN_CHECK_THROWS_WITH(cache.get("model-a", 2, "alpha"), EmbeddingError, "byte length mismatch");
}

GN_TEST("rejects a client that returns the wrong number of vectors") {
	Fixture f;
	auto cache = f.cache({});
	class Short : public FakeClient {
	public:
		Short() : FakeClient("m", [](const std::string&) { return Vector{ 0, 1 }; }) {}
		std::vector<Vector> embed(std::span<const std::string>) override { return {}; }
	} inner;
	CachedEmbeddingClient client(inner, cache);
	const std::vector<std::string> texts{ "a" };
	GN_CHECK_THROWS_WITH(client.embed(texts), EmbeddingError, "returned 0 vectors for 1 cache misses");
}

//--- SQLite 版と PostgreSQL 版で結果が揃うことを見るケース (C++ 版で足した) ---

GN_TEST("stores the same float32 little-endian bytes, overwrites on conflict, and keys by format version") {
	Fixture f;
	auto cache = f.cache({ [] { return std::int64_t{ 7 }; } });
	cache.set("model-a", 2, "alpha", { 1.0, -2.5 });
	GN_CHECK((f.raw_entry_bytes("model-a", 2, "alpha") == std::vector<std::uint8_t>{ 0x00, 0x00, 0x80, 0x3F, 0x00, 0x00, 0x20, 0xC0 }));
	cache.set("model-a", 2, "alpha", { 0.5, 0.25 });
	GN_CHECK((cache.require("model-a", 2, "alpha") == Vector{ 0.5, 0.25 }));
	GN_CHECK(!cache.get("model-a", 3, "alpha").has_value());
	GN_CHECK_THROWS_WITH(cache.require("model-b", 2, "alpha"), EmbeddingError, "Embedding cache miss for precomputed text using model model-b");
	const std::vector<gn::embedding::EmbeddingCacheWrite> bad{ { "x", { 1.0, 2.0 } }, { "y", { 1.0 } } };
	GN_CHECK_THROWS_WITH(cache.set_many("model-a", 2, bad), EmbeddingError, "cache write 1 dimension mismatch");
	GN_CHECK(!cache.get("model-a", 2, "x").has_value());	//検査してから書く
}
