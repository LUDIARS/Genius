// Domain: configuration
#pragma once
//設定に書かれた http(s) の絶対 URL を分解する
//  Node 版は WHATWG URL (new URL) で解釈する。WHATWG は "127.1" を 127.0.0.1 に、"\" を "/" に、
//  "/%2e" を "/" に書き換えて受けるが、C++ 版はその書き換えをまねない。設定に普通に書かれる形
//  (scheme://[userinfo@]host[:port][/path][?query][#fragment]、ASCII のみ) だけを受け、それ以外は
//  ConfigError で落とす。受けた URL の正規化結果 (小文字化・既定ポートの省略・空パスの "/") は
//  Node 版と同じになる (tests/config/url_compat_test.cpp で突き合わせる)
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>

namespace gn::config {

struct HttpUrl {
	std::string scheme;		//"http" | "https" (小文字)
	std::string userinfo;	//"@" の前。無ければ空
	std::string host;		//小文字。IPv6 は "[::1]" のように [] 付き
	std::optional<int> port;	//書かれていて、スキームの既定 (80 / 443) でないときだけ
	std::string path;		//"/" から始まる (書かれていなければ "/")
	bool has_query = false;
	bool has_fragment = false;

	std::string origin() const;		//scheme://host[:port]
	std::string href() const;		//origin + path (query と fragment は持たない URL だけに使う)
};

//先頭のスキームだけを見る。無い・解釈できなければ "<label> must be an absolute URL"、
//http / https 以外は "<label> must use http or https" の ConfigError。スキームの長さ (":" の位置) を返す
std::size_t check_http_scheme(std::string_view value, std::string_view label);

//分解できなければ ConfigError ("<label> must be an absolute URL" 等)。http / https 以外は
//"<label> must use http or https"
HttpUrl parse_http_url(std::string_view value, std::string_view label);

}
