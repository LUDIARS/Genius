// Domain: service-link
#include <cstdlib>
#include <map>
#include <string>

#include "check.hpp"
#include "wire/link_config.hpp"

using namespace gn;

namespace {

const std::string FINGERPRINT(64, 'a');

std::map<std::string, std::string> complete() {
	return { { "GENIUS_SERVICE_LINK", "1" }, { "GENIUS_SERVICE_LINK_KEY", "first\\nsecond" }, { "GENIUS_SERVICE_LINK_CERNERE_KEYS", FINGERPRINT },
		{ "GENIUS_CERNERE_CLIENT_ID", "id" }, { "GENIUS_CERNERE_CLIENT_SECRET", "secret" } };
}
std::optional<wire::LinkConfig> read_with(const std::string& name, const std::string& value) {
	auto values = complete();
	values[name] = value;
	return wire::read_link_config(config::fixed_environment(values));
}

}

GN_TEST("設定が無いか 0 なら閉じたまま、1 なら全部を読む") {
	GN_CHECK(!wire::read_link_config(config::fixed_environment({})));
	GN_CHECK(!read_with("GENIUS_SERVICE_LINK", "0"));
	const auto config = read_with("GENIUS_SERVICE_LINK_CERNERE_KEYS", FINGERPRINT + ", " + std::string(64, 'b'));
	GN_CHECK(config.has_value());
	GN_CHECK_EQ(config->private_key_pem, std::string("first\nsecond"));
	GN_CHECK_EQ(config->cernere_keys.size(), std::size_t{ 2 });
	GN_CHECK_EQ(config->cernere_keys.at(1), std::string(64, 'b'));
	GN_CHECK(config->cernere_url.empty());
	GN_CHECK_EQ(read_with("GENIUS_SERVICE_LINK_CERNERE_URL", "wss://cernere.example/link")->cernere_url, std::string("wss://cernere.example/link"));
}

GN_TEST("足りない、形が違う設定を、名前を挙げて断る") {
	for (const char* name : { "GENIUS_SERVICE_LINK_KEY", "GENIUS_SERVICE_LINK_CERNERE_KEYS", "GENIUS_CERNERE_CLIENT_ID", "GENIUS_CERNERE_CLIENT_SECRET" }) {
		GN_CHECK_THROWS_WITH(read_with(name, ""), std::runtime_error, name);
	}
	GN_CHECK_THROWS_WITH(read_with("GENIUS_SERVICE_LINK", "yes"), std::runtime_error, "must be 1 or 0");
	for (const std::string& wrong : { std::string("abc"), std::string(64, 'A'), FINGERPRINT + ",", FINGERPRINT + "," + FINGERPRINT + "," + FINGERPRINT }) {
		GN_CHECK_THROWS_WITH(read_with("GENIUS_SERVICE_LINK_CERNERE_KEYS", wrong), std::runtime_error, "one or two SHA-256");
	}
	GN_CHECK_THROWS_WITH(read_with("GENIUS_SERVICE_LINK_CERNERE_URL", "https://cernere.example"), std::runtime_error, "wss://");
}

GN_TEST("秘密を自分の環境から消す") {
#ifdef _WIN32
	(void)_putenv_s("GENIUS_SERVICE_LINK_KEY", "x");
	(void)_putenv_s("GENIUS_CERNERE_CLIENT_SECRET", "x");
#else
	(void)setenv("GENIUS_SERVICE_LINK_KEY", "x", 1);
	(void)setenv("GENIUS_CERNERE_CLIENT_SECRET", "x", 1);
#endif
	const config::EnvironmentLookup environment = config::process_environment();
	GN_CHECK(environment("GENIUS_SERVICE_LINK_KEY").has_value());
	wire::forget_link_secrets();
	GN_CHECK(!environment("GENIUS_SERVICE_LINK_KEY"));
	GN_CHECK(!environment("GENIUS_CERNERE_CLIENT_SECRET"));
}

GN_TEST_MAIN()
