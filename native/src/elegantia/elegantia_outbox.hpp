// Domain: elegantia-route
#pragma once
//Elegantia への登録の outbox の口 (src/elegantia/elegantia-outbox.ts の ElegantiaOutbox)
//  カードの保存と同じ DB に積むことで、Elegantia に届かない・判定に失敗したときも「送るべきカード」を失わない。失敗は行に残し
//  (last_error / attempts)、次の ingest の flush が拾い直す。本文は持たない: 送るときに clone_cards から読み直すので、編集で
//  sensitive に変わったカードを古い本文のまま送らない。状態の一覧は elegantia_outbox_states.hpp
#include <cstdint>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace gn::elegantia {

enum class ElegantiaOutboxStage { classify, send };

struct ElegantiaOutboxRow {
	std::string card_id;
	std::string state;	//"pending-classify" | "pending-send"
	std::int64_t attempts = 0;

	bool operator==(const ElegantiaOutboxRow&) const = default;
};

//行が無いのに状態を変えようとした (積んでいないカード)。どの行かだけを載せる
class ElegantiaOutboxRowMissing : public std::runtime_error {
public:
	explicit ElegantiaOutboxRowMissing(const std::string& card_id) : std::runtime_error("Elegantia outbox row is missing: " + card_id) {}
};

class ElegantiaOutbox {
public:
	virtual ~ElegantiaOutbox() = default;
	//同じカードは 1 回だけ積む (取り込み直しで状態を巻き戻さない)
	virtual void enqueue(const std::string& card_id) = 0;
	//未処理の行を古い順に limit 件
	virtual std::vector<ElegantiaOutboxRow> list_pending(std::int64_t limit) = 0;
	//以下は行が無ければ ElegantiaOutboxRowMissing
	virtual void mark_classified(const std::string& card_id, bool yes, double probability) = 0;
	virtual void mark_sent(const std::string& card_id, const std::string& elegantia_id) = 0;
	virtual void mark_skipped(const std::string& card_id) = 0;
	//状態は変えずに失敗を記録する (次の flush が試し直す)。error_name は例外の型の名前だけ (本文を載せない)
	virtual void record_failure(const std::string& card_id, ElegantiaOutboxStage stage, const std::string& error_name) = 0;
};

std::string_view outbox_stage_name(ElegantiaOutboxStage stage);

}
