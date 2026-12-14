//test/reembed.test.ts の移植
#include <stdexcept>
#include <string>
#include <vector>

#include "cards/card_repository.hpp"
#include "check.hpp"
#include "embedding/embedding_cache.hpp"
#include "embedding/model_registry.hpp"
#include "embedding/reembed.hpp"
#include "embedding/vector_store.hpp"
#include "migrated_db.hpp"

namespace {

using gn::embedding::Vector;

Vector vector(double first) {
	Vector value(1024, 0.0);
	value[0] = first;
	return value;
}

//embed の中身を差し替えられる偽のクライアント
class FakeClient : public gn::embedding::EmbeddingClient {
public:
	using Embed = std::function<std::vector<Vector>(std::span<const std::string>)>;
	FakeClient(std::string model, Embed embed) : model_(std::move(model)), embed_(std::move(embed)) {}
	const std::string& model() const override { return model_; }
	int dimension() const override { return 1024; }
	void assert_ready() override {}
	std::vector<Vector> embed(std::span<const std::string> texts) override { return embed_(texts); }

private:
	std::string model_;
	Embed embed_;
};

struct Fixture {
	lapilli::sqlite::Database database = gn::test::migrated_database();
	int id = 0;
	gn::cards::CardRepository cards{ database, { [this] { return "card-" + std::to_string(++id); }, [this] { return std::int64_t{ id }; } } };
	gn::embedding::EmbeddingCache cache{ database, { [] { return std::int64_t{ 1 }; } } };
	gn::embedding::EmbeddingModelRegistry models{ database };
	gn::embedding::VectorStore vectors{ database };

	void create_cards() {
		gn::domain::CreateCardInput first;
		first.domain = "work";
		first.visibility = "public";
		first.situation = "first situation";
		first.judgment = "first judgment";
		first.rationale = "first rationale";
		first.confidence = 1;
		first.source_ref = "memory:first";
		first.source_tier = 1;
		const auto first_card = cards.create(first);
		gn::domain::CreateCardInput second = first;
		second.visibility = "sensitive";
		second.situation = "second situation";
		second.judgment = "second judgment";
		second.rationale = "second rationale";
		second.confidence = 0.8;
		second.source_ref = "memory:second";
		second.source_tier = 2;
		const auto second_card = cards.create(second);
		gn::domain::CardPatch patch;
		patch.superseded_by = std::optional<std::string>(second_card.id);
		cards.update(first_card.id, patch);
		vectors.upsert(first_card.id, vector(0.1));
		vectors.upsert(second_card.id, vector(0.1));
		models.activate("old-model", 1024);
	}
};

}

GN_TEST("precomputes every card then atomically replaces vectors and active model") {
	Fixture f;
	f.create_cards();
	std::vector<std::vector<std::string>> batches;
	FakeClient client("new-model", [&](std::span<const std::string> texts) {
		batches.emplace_back(texts.begin(), texts.end());
		std::vector<Vector> result;
		for (std::size_t index = 0; index < texts.size(); ++index) result.push_back(vector(static_cast<double>(index + 1)));
		return result;
	});
	gn::embedding::ReembedService service(f.database, f.cards, f.cache, client, f.models, f.vectors, { 1 });

	GN_CHECK(service.run() == (gn::embedding::ReembedResult{ "new-model", 1024, 2 }));
	GN_CHECK_EQ(batches.size(), std::size_t{ 2 });
	GN_CHECK_EQ(f.vectors.count(), std::int64_t{ 2 });
	GN_CHECK(f.models.get_active() == std::optional(gn::embedding::ActiveEmbeddingModel{ "new-model", 1024 }));
}

GN_TEST("leaves the old index and model active when precomputation fails") {
	Fixture f;
	f.create_cards();
	int calls = 0;
	FakeClient client("broken-model", [&](std::span<const std::string> texts) {
		calls += 1;
		if (calls == 2) throw std::runtime_error("synthetic embedding failure");
		return std::vector<Vector>(texts.size(), vector(1));
	});
	gn::embedding::ReembedService service(f.database, f.cards, f.cache, client, f.models, f.vectors, { 1 });

	GN_CHECK_THROWS_WITH(service.run(), std::runtime_error, "synthetic embedding failure");
	GN_CHECK(f.models.get_active() == std::optional(gn::embedding::ActiveEmbeddingModel{ "old-model", 1024 }));
	GN_CHECK_EQ(f.vectors.count(), std::int64_t{ 2 });
}

//--- C++ 版で足したもの ---

GN_TEST("rejects a model whose dimension differs from the index and a bad batch size") {
	Fixture f;
	class Small : public FakeClient {
	public:
		Small() : FakeClient("small", [](std::span<const std::string>) { return std::vector<Vector>{}; }) {}
		int dimension() const override { return 3; }
	} small;
	GN_CHECK_THROWS_WITH(gn::embedding::ReembedService(f.database, f.cards, f.cache, small, f.models, f.vectors),
		gn::embedding::EmbeddingError, "Cannot reembed 1024-dimensional index with 3-dimensional model");
	FakeClient client("m", [](std::span<const std::string>) { return std::vector<Vector>{}; });
	GN_CHECK_THROWS_WITH(gn::embedding::ReembedService(f.database, f.cards, f.cache, client, f.models, f.vectors, { 0 }),
		gn::embedding::EmbeddingError, "reembed batchSize must be a positive integer");
}

GN_TEST_MAIN()
