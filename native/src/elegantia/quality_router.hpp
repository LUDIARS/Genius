// Domain: elegantia-route
#pragma once
//判断カードのうち「製品の品質基準・実装のアンチパターン」に当たるものを Elegantia へ正式に登録する
//(src/elegantia/quality-router.ts の移植、spec/feature/elegantia-route.md)
//  カードは常に Genius に保存したままで、Elegantia には写しを登録する。保存のときは outbox に積むだけ (ingest を外のサービスの
//  応答で遅らせない) で、判定と送信は ingest の末尾の flush() が行う。失敗した行は outbox に残り、次の flush が試し直す
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>

#include "classify/classifier.hpp"
#include "domain/card.hpp"
#include "elegantia/elegantia_client.hpp"
#include "elegantia/elegantia_outbox.hpp"
#include "elegantia/saved_card_sink.hpp"
#include "ingest/ingest_ports.hpp"
#include "log/warning_sink.hpp"

namespace gn::elegantia {

struct ElegantiaQualityRouterOptions {
	//送る直前にカードを読み直す口 (積んだ後の編集・置き換え・退役を見るため)。無ければ nullopt
	std::function<std::optional<domain::CloneCard>(const std::string& id)> card_by_id;
	ElegantiaOutbox& outbox;
	classify::Classifier& classifier;
	std::shared_ptr<ElegantiaAntipatternSink> sink;	//空なら std::invalid_argument
	//yes とみなす確率の下限。公開面へ出すので誤検知の側を高く見積もる
	double threshold = 0;
	//1 回の flush で処理する outbox の行の上限
	std::int64_t max_per_run = 0;
	log::WarningSink warning_sink;	//空なら stderr
};

// Thread-safety: thread-safe。flush は 1 本ずつ流す。flush の中から flush を呼ばない。
class ElegantiaQualityRouter final : public SavedCardSink, public ingest::IngestElegantiaRoute {
public:
	//card_by_id か sink が空なら std::invalid_argument
	explicit ElegantiaQualityRouter(ElegantiaQualityRouterOptions options);

	//public 以外のカードは outbox にも積まない (判定にも乗せない)
	void on_card_saved(const domain::CloneCard& card) override;

	//同時に走る ingest の run の flush は 1 本ずつ流す (同じ行を二重に判定しないため)。後の flush は先の flush が
	//処理した行を拾わない。1 件ずつの失敗は outbox に残して件数で返す
	ingest::IngestElegantiaStats flush() override;

private:
	enum class Outcome { registered, rejected, failed };

	Outcome process(const ElegantiaOutboxRow& row, const domain::CloneCard& card);
	Outcome fail(const std::string& card_id, ElegantiaOutboxStage stage, const std::exception_ptr& error);

	ElegantiaQualityRouterOptions options_;
	std::mutex flush_mutex_;
};

}
