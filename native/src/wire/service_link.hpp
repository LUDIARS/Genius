// Domain: service-link
//@spec サービス間の接続
#pragma once
//サービスどうしの通信の入口 (Celeritas の Node)。相手がだれかは、Cernere の登録で確かめる
//  - 登録の一覧が届くまでは Cernere のほかとつながらない。届いた後は、鍵と資格の両方が合う要求だけがハンドラへ来る
//  - Cernere につながらなくても始まり、つながるまで試し続ける。HTTP の口には影響しない
#include <cstddef>
#include <memory>
#include <string>
#include <vector>

#include <celeritas/operation.hpp>

#include "log/warning_sink.hpp"
#include "wire/link_config.hpp"

namespace gn::wire {

inline constexpr const char* OWN_SERVICE = "genius";

struct ServiceLinkOptions {
	LinkConfig config;
	std::vector<celeritas::Operation> operations;
	std::size_t workers = 4;	//ハンドラの糸。待つハンドラの、同時に進める数より多くする
	log::WarningSink log;
	//同じ PC での名前。空なら genius と cernere。並べて動かす試験だけが替える
	std::string local_name{};
	std::string cernere_local_name{};
};

//Thread-safety: thread-safe。ハンドラが使う物は、ServiceLink より長く生かす
class ServiceLink {
public:
	//始められなければ std::runtime_error (鍵の値は文面に入れない)
	explicit ServiceLink(ServiceLinkOptions options);
	~ServiceLink();
	ServiceLink(const ServiceLink&) = delete;
	ServiceLink& operator=(const ServiceLink&) = delete;

	//自分の公開鍵の指紋。Cernere に登録したものと見比べる
	const std::string& key_sha256() const;
	//受けるのをやめ、動いているハンドラが戻るのを待つ。重ねて呼んでよい
	void stop();

private:
	struct Impl;
	std::unique_ptr<Impl> impl_;
};

}
