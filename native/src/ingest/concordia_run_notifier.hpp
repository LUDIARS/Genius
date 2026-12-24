// Domain: notification
#pragma once
//run が failed / completed-with-errors で終わったことを Concordia の chat へ POST する (src/ingest/concordia-run-notifier.ts の移植)
//  経路は Concordia の正本 POST /v1/chat。載せるのは run id・source の名前・失敗の件数・エラーの種類と文面の要約・source から見た
//  locator だけで、文書の本文・カードの本文・絶対パスは載せない (spec/feature/operations.md §4)
#include <stdexcept>
#include <string>

#include "ingest/ingest_ports.hpp"
#include "net/fetch.hpp"

namespace gn::ingest {

//届かない・2xx でない
class ConcordiaNotifyError : public std::runtime_error {
public:
	explicit ConcordiaNotifyError(const std::string& message) : std::runtime_error(message) {}
};

struct ConcordiaRunNotifierOptions {
	std::string base_url;	//loopback だけ (genius.config.json の notify.concordiaBaseUrl)
	net::Fetch fetch{};
};

class ConcordiaRunNotifier final : public IngestRunNotifier {
public:
	//base_url が loopback でなければ config::ConfigError
	explicit ConcordiaRunNotifier(ConcordiaRunNotifierOptions options);

	//投げるのは ConcordiaNotifyError だけ
	void notify_run_outcome(const IngestRunNotification& notification) override;

private:
	std::string chat_url_;
	net::Fetch fetch_;
};

//通知の本文 (Concordia の上限 2000 に収める。再処理のコマンドは失敗の明細より前に置き、切り詰めで落ちないようにする)
std::string format_notification_text(const IngestRunNotification& notification);

}
