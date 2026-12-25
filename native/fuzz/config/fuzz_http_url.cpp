// Domain: configuration
//@spec SPEC-GENIUS-NATIVE-FUZZ
//設定と環境変数の URL、要求の Origin
#include "config/errors.hpp"
#include "config/http_url.hpp"
#include "config/loopback_url.hpp"
#include "fuzz_support.hpp"

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
	using namespace gn;
	const std::string text = fuzz::bytes_of(data, size);
	fuzz::refuses<config::ConfigError>([&] {
		const config::HttpUrl url = config::parse_http_url(text, "url");
		fuzz::require(url.scheme == "http" || url.scheme == "https", "the scheme is http or https");
		fuzz::require(!url.host.empty(), "the host is not empty");
		fuzz::require(!url.port || (*url.port >= 0 && *url.port <= 65535), "the port is in range");
		fuzz::require(url.path.starts_with('/'), "the path starts with a slash");
		fuzz::require(config::parse_http_url(url.href(), "url").href() == url.href(), "a normalized URL is stable");
	});
	fuzz::refuses<config::ConfigError>([&] {
		//末尾の "/" を 1 つ落とすだけなので、"//" で終わる URL は読み直すともう 1 つ短くなる (Node 版と同じ)。受けることだけを見る
		static_cast<void>(config::assert_loopback_http_url(config::normalize_loopback_http_url(text, "url"), "url"));
	});
	static_cast<void>(config::is_loopback_origin(text));
	return 0;
}
