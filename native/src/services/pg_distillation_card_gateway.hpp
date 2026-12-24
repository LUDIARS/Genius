// Domain: cards-store
#pragma once
//蒸留のカードの保存先の PostgreSQL 版 (src/services/distillation-card-gateway.ts の移植、W4b-4)
//  似たカードは同じ象限 (domain × visibility) の active なカードから、コサイン距離で最も近い 1 枚を探す。
//  呼び出しごとに pool から接続を借りる (ingest の run のスレッドから呼ばれる)
#include <portus/db.hpp>

#include "distill/distillation_service.hpp"
#include "embedding/types.hpp"
#include "services/card_service.hpp"

namespace gn::services {

class PgDistillationCardGateway final : public distill::DistillationCardGateway {
public:
	PgDistillationCardGateway(portus::DbPool& pool, embedding::EmbeddingClient& embedder, CardService& cards);

	std::optional<domain::CloneCard> find_by_source_ref(const std::string& source_ref) override;
	//threshold はコサイン類似度 (-1〜1)。外れたら std::invalid_argument
	std::optional<domain::CloneCard> find_duplicate(const domain::DistilledCard& card, double threshold) override;
	domain::CloneCard save_checked(const domain::CreateCardInput& input) override;
	domain::CloneCard replace_checked(const domain::CreateCardInput& input, const std::string& superseded_card_id) override;

private:
	portus::DbPool& pool_;
	embedding::EmbeddingClient& embedder_;
	CardService& cards_;
};

}
