// Domain: elegantia-route
//test/elegantia/catalog-port.test.ts の移植 (ケース名は TS の it('…') と同じ)
#include <string>

#include "check.hpp"
#include "config/errors.hpp"
#include "elegantia/catalog_port.hpp"

using gn::config::ConfigError;
using gn::elegantia::catalog_service_port;

namespace {

//<repo>/excubitor.catalog.yaml の形をした合成の断片 (行末は \r\n)
const std::string CATALOG =
	"# fixture catalog\r\n"
	"services:\r\n"
	"  - code: other\r\n"
	"    port: 1111\r\n"
	"  - name: Fixture Elegantia\r\n"
	"    code: \"elegantia\"   # quoted value with a comment\r\n"
	"    port: 17999\r\n"
	"    health:\r\n"
	"      type: http\r\n"
	"      port: 2222\r\n"
	"    env:\r\n"
	"      - port: 3333\r\n";

}

GN_TEST("reads the item-level port of the requested service, ignoring nested keys") {
	GN_CHECK_EQ(catalog_service_port(CATALOG, "elegantia"), 17999);
	GN_CHECK_EQ(catalog_service_port(CATALOG, "other"), 1111);
}

GN_TEST("fails loudly when the service, its port or the list is missing") {
	GN_CHECK_THROWS_WITH(catalog_service_port(CATALOG, "absent"), ConfigError, "no service with code");
	GN_CHECK_THROWS_WITH(catalog_service_port("services:\n  - code: elegantia\n", "elegantia"), ConfigError, "has no port");
	GN_CHECK_THROWS_WITH(catalog_service_port("other: 1\n", "elegantia"), ConfigError, "no top-level services");
}

GN_TEST("rejects duplicated, non-numeric and out-of-range ports instead of guessing") {
	const std::string duplicated = "services:\n  - code: elegantia\n    port: 1\n  - code: elegantia\n    port: 2\n";
	GN_CHECK_THROWS_WITH(catalog_service_port(duplicated, "elegantia"), ConfigError, "more than once");
	GN_CHECK_THROWS_WITH(catalog_service_port("services:\n  - code: elegantia\n    port: ${PORT}\n", "elegantia"), ConfigError, "non-numeric");
	GN_CHECK_THROWS_WITH(catalog_service_port("services:\n  - code: elegantia\n    port: 70000\n", "elegantia"), ConfigError, "out-of-range");
}

GN_TEST("stops at the next top-level key") {
	const std::string text = "services:\n  - code: a\n    port: 10\nextra:\n  - code: elegantia\n    port: 20\n";
	GN_CHECK_THROWS_WITH(catalog_service_port(text, "elegantia"), ConfigError, "no service");
}

GN_TEST("rejects a port with a leading zero because YAML 1.1 would read it as octal") {
	GN_CHECK_THROWS_WITH(catalog_service_port("services:\n  - code: e\n    port: 017999\n", "e"), ConfigError, "leading zero");
	GN_CHECK_THROWS_WITH(catalog_service_port("services:\n  - code: e\n    port: '04230'\n", "e"), ConfigError, "leading zero");
	GN_CHECK_THROWS_WITH(catalog_service_port("services:\n  - code: e\n    port: 0\n", "e"), ConfigError, "out-of-range");
}

//--- C++ 版で足したケース ---

GN_TEST("rejects huge ports") {
	GN_CHECK_THROWS_WITH(catalog_service_port("services:\n  - code: e\n    port: 123456789012345678901234\n", "e"), ConfigError, "out-of-range");
}

GN_TEST_MAIN()
