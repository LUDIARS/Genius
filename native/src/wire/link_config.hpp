// Domain: service-link
//@spec サービス間の接続
#pragma once
//サービス間の接続の設定 (spec/interface/service-link.md「設定」)。GENIUS_SERVICE_LINK=1 のときだけ開く
#include <optional>
#include <string>
#include <vector>

#include "config/environment.hpp"

namespace gn::wire {

struct LinkConfig {
	std::string private_key_pem;			//秘匿値。Ed25519
	std::vector<std::string> cernere_keys;	//Cernere の公開鍵の指紋。鍵を替える間だけ 2 つ
	std::string cernere_url;				//空なら同じ PC だけを探す
	std::string client_id;
	std::string client_secret;				//秘匿値
};

//閉じているなら空。足りない・形が違うなら std::runtime_error (秘密の値は文面に入れない)
std::optional<LinkConfig> read_link_config(const config::EnvironmentLookup& environment);

//開いていなくても、置いてある秘密を子プロセス (蒸留の CLI など) へ渡さないように、自分の環境から消す。ほかの糸が動き出す前に呼ぶ
void forget_link_secrets();

}
