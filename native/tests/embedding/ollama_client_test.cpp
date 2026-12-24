// Domain: embedding
//test/embedding-client.test.ts の OllamaEmbeddingClient の部分の移植 (CachedEmbeddingClient の 2 件は embedding_cache_test)
//  fetch は差し替える (Node 版の options.fetch と同じ)。実際の Ollama に繋ぐ 1 件 (GENIUS_TEST_OLLAMA=1 のときだけ) は移さない
#include <string>
#include <vector>

#include "check.hpp"
#include "config/errors.hpp"
#include "embedding/ollama_client.hpp"
#include "json/parse.hpp"
#include "json/stringify.hpp"

namespace {

using gn::embedding::EmbeddingError;
using gn::embedding::OllamaEmbeddingClient;
using gn::embedding::OllamaEmbeddingClientOptions;
using gn::embedding::Vector;

portus::FetchResponse json_response(const std::string& body, int status = 200) {
	portus::FetchResponse response;
	response.status = status;
	response.body = body;
	return response;
}

OllamaEmbeddingClientOptions options(int dimension, gn::net::Fetch fetch) {
	OllamaEmbeddingClientOptions value;
	value.base_url = "http://127.0.0.1:11434";
	value.model = "bge-m3";
	value.dimension = dimension;
	value.fetch = std::move(fetch);
	return value;
}

std::vector<Vector> embed(OllamaEmbeddingClient& client, std::vector<std::string> texts) { return client.embed(texts); }

}

GN_TEST("checks model readiness and uses native /api/embed without redirects") {
	OllamaEmbeddingClient client(options(3, [](const std::string& url, const portus::FetchRequest& request) {
		if (request.return_redirects) throw gn::test::Failure("redirects must stay errors");
		if (url.ends_with("/api/tags")) return json_response(R"({"models":[{"name":"bge-m3:latest"}]})");
		if (!url.ends_with("/api/embed")) throw gn::test::Failure("unexpected url " + url);
		const auto body = gn::json::parse(request.body);
		GN_CHECK_EQ(body.find("model")->as_string(), std::string("bge-m3"));
		const auto& input = body.find("input")->as_array();
		if (input.size() == 1) {
			GN_CHECK(input[0].as_string().find("readiness probe") != std::string::npos);
			return json_response(R"({"model":"bge-m3:latest","embeddings":[[1,0,0]]})");
		}
		GN_CHECK_EQ(gn::json::stringify(body.find("input")->as_array()), std::string(R"(["first","second"])"));
		return json_response(R"({"model":"bge-m3:latest","embeddings":[[1,0,0],[0,1,0]]})");
	}));

	client.assert_ready();
	GN_CHECK(embed(client, {"first", "second"}) == (std::vector<Vector>{{1, 0, 0}, {0, 1, 0}}));
}

GN_TEST("sends num_gpu only when it is explicitly configured") {
	std::vector<std::string> bodies;
	auto value = options(2, [&](const std::string&, const portus::FetchRequest& request) {
		bodies.push_back(request.body);
		return json_response(R"({"model":"bge-m3","embeddings":[[1,0]]})");
	});
	value.num_gpu = 0;
	OllamaEmbeddingClient client(value);
	GN_CHECK(embed(client, {"explicit CPU request"}) == (std::vector<Vector>{{1, 0}}));
	GN_CHECK(bodies == (std::vector<std::string>{R"({"model":"bge-m3","input":["explicit CPU request"],"options":{"num_gpu":0}})"}));
}

GN_TEST("sends keep_alive only when it is explicitly configured") {
	std::vector<std::string> bodies;
	auto value = options(2, [&](const std::string&, const portus::FetchRequest& request) {
		bodies.push_back(request.body);
		return json_response(R"({"model":"bge-m3","embeddings":[[1,0]]})");
	});
	value.keep_alive = "30m";
	OllamaEmbeddingClient client(value);
	GN_CHECK(embed(client, {"explicit keep-alive request"}) == (std::vector<Vector>{{1, 0}}));
	GN_CHECK(bodies == (std::vector<std::string>{R"({"model":"bge-m3","input":["explicit keep-alive request"],"keep_alive":"30m"})"}));
}

GN_TEST("rejects an empty keepAlive instead of silently ignoring it") {
	auto value = options(2, {});
	value.keep_alive = "   ";
	GN_CHECK_THROWS_WITH(OllamaEmbeddingClient(value), EmbeddingError, "keepAlive must not be empty");
}

GN_TEST("fails explicitly for missing models and malformed dimensions") {
	OllamaEmbeddingClient missing_model(options(3, [](const std::string&, const portus::FetchRequest&) {
		return json_response(R"({"models":[{"name":"different:latest"}]})");
	}));
	GN_CHECK_THROWS_WITH(missing_model.assert_ready(), EmbeddingError, "not pulled");

	OllamaEmbeddingClient wrong_dimension(options(3, [](const std::string&, const portus::FetchRequest&) {
		return json_response(R"({"model":"bge-m3","embeddings":[[1,2]]})");
	}));
	GN_CHECK_THROWS_WITH(embed(wrong_dimension, {"text"}), EmbeddingError, "dimension mismatch");
}

GN_TEST("does not copy an Ollama error body into embedding errors") {
	OllamaEmbeddingClient client(options(3, [](const std::string&, const portus::FetchRequest&) {
		return json_response("sensitive input echoed here", 500);
	}));
	try {
		embed(client, {"private input"});
		throw gn::test::Failure("expected EmbeddingError");
	} catch (const EmbeddingError& error) {
		GN_CHECK_EQ(std::string(error.what()), std::string("Ollama request failed with HTTP 500"));
	}
}

GN_TEST("rejects external base URLs before making a request") {
	auto value = options(1024, {});
	value.base_url = "https://embedding.invalid";
	GN_CHECK_THROWS_WITH(OllamaEmbeddingClient(value), gn::config::ConfigError, "loopback host");
}

//--- C++ 版で足したもの ---

GN_TEST("rejects malformed embed responses and empty inputs with the Node messages") {
	auto respond = [](std::string body) {
		return [body](const std::string&, const portus::FetchRequest&) { return json_response(body); };
	};
	OllamaEmbeddingClient other_model(options(2, respond(R"({"model":"other","embeddings":[[1,0]]})")));
	GN_CHECK_THROWS_WITH(embed(other_model, {"a"}), EmbeddingError, "Ollama returned model other, expected bge-m3");
	OllamaEmbeddingClient missing(options(2, respond(R"({"model":"bge-m3"})")));
	GN_CHECK_THROWS_WITH(embed(missing, {"a"}), EmbeddingError, "Ollama /api/embed response is missing embeddings[]");
	OllamaEmbeddingClient count(options(2, respond(R"({"embeddings":[]})")));
	GN_CHECK_THROWS_WITH(embed(count, {"a"}), EmbeddingError, "Ollama returned 0 embeddings for 1 inputs");
	OllamaEmbeddingClient strings(options(2, respond(R"({"embeddings":[[1,"0"]]})")));
	GN_CHECK_THROWS_WITH(embed(strings, {"a"}), EmbeddingError, "Ollama embedding 0 is not a numeric array");
	OllamaEmbeddingClient broken(options(2, respond("{")));
	GN_CHECK_THROWS_WITH(embed(broken, {"a"}), EmbeddingError, "Ollama returned invalid JSON for /api/embed");
	OllamaEmbeddingClient never(options(2, [](const std::string&, const portus::FetchRequest&) -> portus::FetchResponse {
		throw gn::test::Failure("must not be called");
	}));
	GN_CHECK(embed(never, {}).empty());
	GN_CHECK_THROWS_WITH(embed(never, {"ok", "\xE3\x80\x80"}), EmbeddingError, "Embedding input 1 must not be empty");
	OllamaEmbeddingClient down(options(2, [](const std::string&, const portus::FetchRequest&) -> portus::FetchResponse {
		throw portus::FetchError("connection refused");
	}));
	GN_CHECK_THROWS_WITH(embed(down, {"a"}), EmbeddingError, "Ollama request failed: http://127.0.0.1:11434/api/embed");
}

GN_TEST("validates the numeric options like Number.isSafeInteger") {
	GN_CHECK_THROWS_WITH(OllamaEmbeddingClient(options(0, {})), EmbeddingError, "dimension must be a positive integer");
	auto timeout = options(2, {});
	timeout.timeout_ms = 0;
	GN_CHECK_THROWS_WITH(OllamaEmbeddingClient(timeout), EmbeddingError, "Ollama timeout must be a positive integer");
	auto gpu = options(2, {});
	gpu.num_gpu = -1;
	GN_CHECK_THROWS_WITH(OllamaEmbeddingClient(gpu), EmbeddingError, "Ollama numGpu must be a non-negative integer");
	auto blank = options(2, {});
	blank.model = " ";
	GN_CHECK_THROWS_WITH(OllamaEmbeddingClient(blank), EmbeddingError, "Ollama model must not be empty");
}

GN_TEST_MAIN()
