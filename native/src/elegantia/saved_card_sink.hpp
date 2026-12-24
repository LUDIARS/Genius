// Domain: elegantia-route
#pragma once
//保存した (新規・統合) カードの受け口 (src/elegantia/quality-router.ts の SavedCardSink)
//  受け口は outbox へ積むだけで、外部への送信は ingest の最後に行う。実装 (ElegantiaQualityRouter) は W4
#include "domain/card.hpp"

namespace gn::elegantia {

class SavedCardSink {
public:
	virtual ~SavedCardSink() = default;
	virtual void on_card_saved(const domain::CloneCard& card) = 0;
};

}
