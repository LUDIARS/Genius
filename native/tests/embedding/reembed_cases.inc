//test/reembed.test.ts の移植。SQLite 版と PostgreSQL 版が同じケースを通す。
//読み込む側が先に Fixture を定義する: cards・cache・models・vectors・service(client, options)。
//create_cards(f) はこのファイルの中で定義する
#include <functional>
#include <stdexcept>
#include <string>
#include <vector>

#include "check.hpp"
#include "embedding/reembed_core.hpp"
#include "embedding/types.hpp"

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

}

//2 枚のカード (1 枚目は 2 枚目に置き換え済み) と古い索引・古いモデル
template <class F>
void create_cards(F& f) {
	auto& cards = f.cards;
	auto& vectors = f.vectors;
	auto& models = f.models;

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

GN_TEST("precomputes every card then atomically replaces vectors and active model") {
	Fixture f;
	create_cards(f);
	std::vector<std::vector<std::string>> batches;
	FakeClient client("new-model", [&](std::span<const std::string> texts) {
		batches.emplace_back(texts.begin(), texts.end());
		std::vector<Vector> result;
		for (std::size_t index = 0; index < texts.size(); ++index) result.push_back(vector(static_cast<double>(index + 1)));
		return result;
	});
	auto service = f.service(client, { 1 });

	GN_CHECK(service.run() == (gn::embedding::ReembedResult{ "new-model", 1024, 2 }));
	GN_CHECK_EQ(batches.size(), std::size_t{ 2 });
	GN_CHECK_EQ(f.vectors.count(), std::int64_t{ 2 });
	GN_CHECK(f.models.get_active() == std::optional(gn::embedding::ActiveEmbeddingModel{ "new-model", 1024 }));
}

GN_TEST("leaves the old index and model active when precomputation fails") {
	Fixture f;
	create_cards(f);
	int calls = 0;
	FakeClient client("broken-model", [&](std::span<const std::string> texts) {
		calls += 1;
		if (calls == 2) throw std::runtime_error("synthetic embedding failure");
		return std::vector<Vector>(texts.size(), vector(1));
	});
	auto service = f.service(client, { 1 });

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
	GN_CHECK_THROWS_WITH(f.service(small, {}),
		gn::embedding::EmbeddingError, "Cannot reembed 1024-dimensional index with 3-dimensional model");
	FakeClient client("m", [](std::span<const std::string>) { return std::vector<Vector>{}; });
	GN_CHECK_THROWS_WITH(f.service(client, { 0 }),
		gn::embedding::EmbeddingError, "reembed batchSize must be a positive integer");
}

