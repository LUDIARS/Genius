// Domain: notification
#pragma once
//run が failed / completed-with-errors で終わったことを Concordia の chat へ POST する (src/ingest/concordia-run-notifier.ts の移植)
//  送り先は 2 つ。鍵が無ければ POST /v1/chat (Node 版と同じ)、鍵があれば C++ 版の Concordia の POST /v1/notices
//  (同じ notice_id は 1 度だけ人に出る)。どちらでも、載せるのは run id・source の名前・失敗の件数・エラーの種類と文面の要約・source から見た
//  locator だけで、文書の本文・カードの本文・絶対パスは載せない (spec/feature/operations.md §4)
#include <stdexcept>
#include <string>
#include <string_view>

#include "ingest/ingest_ports.hpp"
#include "json/value.hpp"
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
	std::string client_token{};	//秘匿値。Concordia が Genius に渡した、notices:write を許す鍵。空なら /v1/chat へ送る
};

class ConcordiaRunNotifier final : public IngestRunNotifier {
public:
	//base_url が loopback でなければ config::ConfigError
	explicit ConcordiaRunNotifier(ConcordiaRunNotifierOptions options);

	//投げるのは ConcordiaNotifyError だけ
	void notify_run_outcome(const IngestRunNotification& notification) override;

private:
	void post(std::string_view path, const json::Value& body);

	std::string origin_;
	net::Fetch fetch_;
	std::string client_token_;
};

//通知の本文 (maximum は UTF-16 の符号単位。再処理のコマンドは失敗の明細より前に置き、切り詰めで落ちないようにする)
constexpr std::size_t MAX_CHAT_TEXT_LENGTH = 2000;	//POST /v1/chat の上限
constexpr std::size_t MAX_NOTICE_TEXT_LENGTH = 1800;	//POST /v1/notices の上限
std::string format_notification_text(const IngestRunNotification& notification, std::size_t maximum = MAX_CHAT_TEXT_LENGTH);

}
