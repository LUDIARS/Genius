// Domain: ingest-pipeline
#pragma once
//DistillationService を ingest の蒸留の口 (DocumentDistiller・DiscardCapableDistiller) につなぐ
//  Node 版は DistillationService をそのまま渡せる (構造的な型)。C++ 版では口ごとに型が違うので薄く包む
#include "distill/distillation_service.hpp"
#include "ingest/ended_session_distiller.hpp"

namespace gn::ingest {

class DistillationServiceDistiller final : public DiscardCapableDistiller {
public:
	//service は包んだものより長く生きること
	explicit DistillationServiceDistiller(distill::DistillationService& service) : service_(service) {}

	distill::DistillationResult distill(const readers::SourceDocument& document) override { return service_.distill(document); }
	distill::DiscardedDistillationResult distill_discarded(const readers::SourceDocument& document, const std::string& reason) override {
		return service_.distill_discarded(document, reason);
	}

private:
	distill::DistillationService& service_;
};

}
