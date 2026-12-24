// Domain: embedding
#include "embedding/ollama_client.hpp"

#include <exception>

#include "config/loopback_url.hpp"
#include "json/parse.hpp"
#include "json/stringify.hpp"
#include "net/ollama_model.hpp"
#include "net/response_json.hpp"
#include "embedding/vector_codec.hpp"
#include "text/js_string.hpp"

namespace gn::embedding {
namespace {

constexpr std::int64_t DEFAULT_TIMEOUT_MS = 30000;
constexpr std::int64_t MAX_SAFE_INTEGER = 9007199254740991LL;
constexpr std::int64_t MAX_DIMENSION = 2147483647LL;	//EmbeddingClient::dimension は int
constexpr const char* READINESS_PROBE_TEXT = "Genius local embedding readiness probe";

//`${baseUrl.replace(/\/$/, "")}/${path.replace(/^\//, "")}`
std::string endpoint(const std::string& base_url, const std::string& path) {
	const std::string base = base_url.ends_with('/') ? base_url.substr(0, base_url.size() - 1) : base_url;
	return base + "/" + (path.starts_with('/') ? path.substr(1) : path);
}

bool is_safe_integer(std::int64_t value) { return value >= -MAX_SAFE_INTEGER && value <= MAX_SAFE_INTEGER; }

}

OllamaEmbeddingClient::OllamaEmbeddingClient(OllamaEmbeddingClientOptions options)
	: base_url_(config::normalize_loopback_http_url(options.base_url, "Ollama baseUrl")),
	  model_(text::js_trim(options.model)),
	  fetch_(net::or_default(std::move(options.fetch))) {
	if (model_.empty()) throw EmbeddingError("Ollama model must not be empty");
	if (options.dimension <= 0 || options.dimension > MAX_DIMENSION) {
		throw EmbeddingError("Ollama embedding dimension must be a positive integer");
	}
	dimension_ = static_cast<int>(options.dimension);
	const std::int64_t timeout_ms = options.timeout_ms.value_or(DEFAULT_TIMEOUT_MS);
	if (timeout_ms <= 0 || !is_safe_integer(timeout_ms)) throw EmbeddingError("Ollama timeout must be a positive integer");
	timeout_ms_ = net::clamp_timeout_ms(timeout_ms);
	if (options.num_gpu && (*options.num_gpu < 0 || !is_safe_integer(*options.num_gpu))) {
		throw EmbeddingError("Ollama numGpu must be a non-negative integer");
	}
	num_gpu_ = options.num_gpu;
	if (options.keep_alive && text::js_trim(*options.keep_alive).empty()) {
		throw EmbeddingError("Ollama keepAlive must not be empty");
	}
	keep_alive_ = std::move(options.keep_alive);
}

json::Value OllamaEmbeddingClient::request_json(const std::string& path, portus::FetchRequest request) {
	const std::string url = endpoint(base_url_, path);
	//return_redirects は既定の false: 3xx は FetchError (Node 版の redirect: "error")
	request.timeout_ms = timeout_ms_;
	portus::FetchResponse response;
	try {
		response = fetch_(url, request);
	} catch (const std::exception&) {
		throw EmbeddingError("Ollama request failed: " + url);
	}
	if (!response.ok()) throw EmbeddingError("Ollama request failed with HTTP " + std::to_string(response.status));
	try {
		return net::parse_response_json(response.body);
	} catch (const json::ParseError&) {
		throw EmbeddingError("Ollama returned invalid JSON for " + path);
	}
}

void OllamaEmbeddingClient::assert_ready() {
	portus::FetchRequest request;
	request.method = "GET";
	const json::Value response = request_json("/api/tags", request);
	const json::Value* models = response.is_object() ? response.find("models") : nullptr;
	if (models == nullptr || !models->is_array()) throw EmbeddingError("Ollama /api/tags response is missing models[]");
	bool available = false;
	for (const auto& entry : models->as_array()) {
		for (const char* key : {"name", "model"}) {
			const json::Value* value = entry.find(key);
			if (value != nullptr && value->is_string() && net::ollama_models_match(value->as_string(), model_)) available = true;
		}
	}
	if (!available) throw EmbeddingError("Ollama model is not pulled: " + model_);
	//tags だけでは壊れた GPU の runner や次元の違うモデルに気づけない。設定どおりの経路で 1 回埋め込んで、
	//要求を受ける前に起動を止める
	const std::string probe = READINESS_PROBE_TEXT;
	embed(std::span<const std::string>(&probe, 1));
}

std::vector<Vector> OllamaEmbeddingClient::embed(std::span<const std::string> texts) {
	if (texts.empty()) return {};
	json::Value::Array input;
	for (std::size_t index = 0; index < texts.size(); ++index) {
		if (text::js_trim(texts[index]).empty()) {
			throw EmbeddingError("Embedding input " + std::to_string(index) + " must not be empty");
		}
		input.push_back(json::Value(texts[index]));
	}
	auto body = json::Value::object();
	body.set("model", model_);
	body.set("input", json::Value(std::move(input)));
	if (num_gpu_) {
		auto ollama_options = json::Value::object();
		ollama_options.set("num_gpu", static_cast<double>(*num_gpu_));
		body.set("options", std::move(ollama_options));
	}
	if (keep_alive_) body.set("keep_alive", *keep_alive_);

	portus::FetchRequest request;
	request.method = "POST";
	request.headers.push_back({"content-type", "application/json"});
	request.body = json::stringify(body);
	const json::Value response = request_json("/api/embed", request);

	const json::Value* returned_model = response.is_object() ? response.find("model") : nullptr;
	if (returned_model != nullptr && returned_model->is_string() && !net::ollama_models_match(returned_model->as_string(), model_)) {
		throw EmbeddingError("Ollama returned model " + returned_model->as_string() + ", expected " + model_);
	}
	const json::Value* embeddings = response.is_object() ? response.find("embeddings") : nullptr;
	if (embeddings == nullptr || !embeddings->is_array()) throw EmbeddingError("Ollama /api/embed response is missing embeddings[]");
	const auto& list = embeddings->as_array();
	if (list.size() != texts.size()) {
		throw EmbeddingError("Ollama returned " + std::to_string(list.size()) + " embeddings for " + std::to_string(texts.size()) + " inputs");
	}
	std::vector<Vector> vectors;
	vectors.reserve(list.size());
	for (std::size_t index = 0; index < list.size(); ++index) {
		const std::string label = "Ollama embedding " + std::to_string(index);
		if (!list[index].is_array()) throw EmbeddingError(label + " is not a numeric array");
		Vector vector;
		for (const auto& component : list[index].as_array()) {
			if (!component.is_number()) throw EmbeddingError(label + " is not a numeric array");
			vector.push_back(component.as_number());
		}
		validate_vector(vector, dimension_, label);
		vectors.push_back(std::move(vector));
	}
	return vectors;
}

}
