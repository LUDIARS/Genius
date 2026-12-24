// Domain: elegantia-route
#pragma once
//Elegantia への登録の outbox の PostgreSQL 版 (src/elegantia/elegantia-outbox.ts の移植)
//  保存の受け口 (蒸留) と flush (ingest の末尾) は ingest の run のスレッドから呼ばれ、run は同時に走ることがあるので、
//  呼び出しごとに pool から接続を借りる (1 本の Session を共有しない)
#include <portus/db.hpp>

#include "clock/now_ms.hpp"
#include "elegantia/elegantia_outbox.hpp"

namespace gn::elegantia {

class PgElegantiaOutbox final : public ElegantiaOutbox {
public:
	explicit PgElegantiaOutbox(portus::DbPool& pool, clock::Clock clock = {});

	void enqueue(const std::string& card_id) override;
	//limit が 1 以上の安全な整数でなければ std::out_of_range
	std::vector<ElegantiaOutboxRow> list_pending(std::int64_t limit) override;
	void mark_classified(const std::string& card_id, bool yes, double probability) override;
	void mark_sent(const std::string& card_id, const std::string& elegantia_id) override;
	void mark_skipped(const std::string& card_id) override;
	void record_failure(const std::string& card_id, ElegantiaOutboxStage stage, const std::string& error_name) override;

private:
	//1 行だけを変える文 (RETURNING card_id 付き)。変わった行が 1 でなければ ElegantiaOutboxRowMissing
	void update_one(std::string_view sql, std::vector<portus::DbText> params, const std::string& card_id);

	portus::DbPool& pool_;
	clock::Clock clock_;
};

}
