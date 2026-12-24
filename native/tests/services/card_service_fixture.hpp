// Domain: cards-store
#pragma once
//カードの service のテストの枠: 使い捨てのスキーマ・pool を借りる service・同じ点に置く埋め込み・素通しの公開の確認
#include <algorithm>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "cards/pg_card_repository.hpp"
#include "embedding/pg_vector_store.hpp"
#include "pg/values.hpp"
#include "pg_migrated_session.hpp"
#include "services/card_service.hpp"
#include "services/pg_distillation_card_gateway.hpp"
#include "services/pg_query_vector_port.hpp"
#include "stats/pg_stats_repository.hpp"

namespace gn::test {

inline constexpr std::size_t DIMENSION = 1024;

inline embedding::Vector unit_vector(std::size_t axis = 0) {
	embedding::Vector vector(DIMENSION, 0.0);
	vector[axis] = 1;
	return vector;
}

//どの文も同じ点に置く。近傍には全部が入るので、返るかどうかは active の条件だけで決まる
class FixedEmbedder : public embedding::EmbeddingClient {
public:
	const std::string& model() const override { return model_; }
	int dimension() const override { return static_cast<int>(DIMENSION); }
	void assert_ready() override {}
	std::vector<embedding::Vector> embed(std::span<const std::string> texts) override { return { texts.size(), unit_vector() }; }

private:
	std::string model_ = "fixed";
};

class PassThroughGate final : public distill::PublicCardGate {
public:
	domain::DistilledCard check(const domain::DistilledCard& card) override { return card; }
};

struct CardServiceFixture : PgMigratedSession {
	FixedEmbedder embedder;
	PassThroughGate gate;
	cards::PgCardRepository cards{ session };
	embedding::PgVectorStore vectors{ session };
	services::CardService service{ { .pool = *pool, .embedder = embedder, .public_card_gate = gate } };
	services::PgQueryVectorPort query_port{ *pool, static_cast<int>(DIMENSION) };
	stats::PgStatsRepository stats{ session };
	services::PgDistillationCardGateway gateway{ *pool, embedder, service };

	std::int64_t vector_count() { return vectors.count(); }
};

inline domain::CardPatch retired_patch(bool retired) {
	domain::CardPatch patch;
	patch.retired = retired;
	return patch;
}

inline std::vector<std::string> ids_of(const std::vector<domain::CloneCard>& cards) {
	std::vector<std::string> ids;
	for (const auto& card : cards) ids.push_back(card.id);
	return ids;
}

inline std::vector<std::string> sorted(std::vector<std::string> values) {
	std::ranges::sort(values);
	return values;
}

inline query::VectorSearchOptions limit_of(std::int64_t limit) {
	query::VectorSearchOptions options;
	options.limit = limit;
	return options;
}

}
