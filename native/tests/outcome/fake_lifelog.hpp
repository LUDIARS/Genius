// Domain: judgment-outcome
#pragma once
//偽の Memoria と偽の Ollama (行動ログの案のテスト用)。呼ばれた URL と本文を全部控え、「外へ出る呼び出しが無い」を確かめられるようにする
//  Memoria の応答は path (query より前) と date ごとに決める。決めていない path は、空の応答 (その日のデータが無い) を返す
#include <functional>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "check.hpp"
#include "json/parse.hpp"
#include "json/stringify.hpp"
#include "net/fetch.hpp"

namespace gn::test {

inline constexpr const char* FAKE_MEMORIA = "http://127.0.0.1:5180";
inline constexpr const char* FAKE_OLLAMA = "http://127.0.0.1:11434";

struct FakeLifelogCall {
	std::string url;
	std::string method;
	std::string body;
	bool return_redirects = false;
};

struct FakeLifelogServices {
	std::vector<FakeLifelogCall> calls;
	std::map<std::string, std::string> memoria;	//"<path>" か "<path>?date=YYYY-MM-DD" → 本文
	std::map<std::string, int> memoria_status;	//"<path>" → 200 以外の status
	std::set<std::string> near_words;	//この語を含む文だけがカードに近い (ほかは直交)
	std::function<std::string(const std::string& body)> chat;	///api/chat の本文 → LLM の出力。空なら呼ばれたら失敗

	net::Fetch fetch() {
		return [this](const std::string& url, const portus::FetchRequest& request) {
			calls.push_back({ .url = url, .method = request.method, .body = request.body, .return_redirects = request.return_redirects });
			if (url.starts_with(FAKE_MEMORIA)) return memoria_response(url.substr(std::string(FAKE_MEMORIA).size()));
			if (url == std::string(FAKE_OLLAMA) + "/api/embed") return embed(request.body);
			if (url == std::string(FAKE_OLLAMA) + "/api/chat") return chat_response(request.body);
			throw Failure("unexpected outgoing call: " + url);
		};
	}

	std::size_t count(const std::string& needle) const {
		std::size_t found = 0;
		for (const FakeLifelogCall& call : calls) found += call.url.find(needle) != std::string::npos ? 1U : 0U;
		return found;
	}

private:
	static portus::FetchResponse response(std::string body, int status = 200) {
		portus::FetchResponse result;
		result.status = status;
		result.body = std::move(body);
		return result;
	}

	static std::string empty_body(const std::string& path) {
		if (path == "/api/activity/work-time") return R"({"work_total_sec":0,"by_kind":[]})";
		if (path == "/api/worklog/browsing") return R"({"visits":[],"top_domains":[]})";
		if (path == "/api/locations/days") return R"({"days":[]})";
		if (path == "/api/locations") return R"({"points":[]})";
		if (path == "/api/meals") return R"({"meals":[],"total":0})";
		return R"({"items":[]})";
	}

	portus::FetchResponse memoria_response(const std::string& endpoint) {
		const std::string path = endpoint.substr(0, endpoint.find('?'));
		if (const auto status = memoria_status.find(path); status != memoria_status.end()) return response("{\"error\":\"secret detail\"}", status->second);
		const std::size_t date = endpoint.find("date=");
		if (date != std::string::npos) {
			if (const auto found = memoria.find(path + "?" + endpoint.substr(date, 15)); found != memoria.end()) return response(found->second);
		} else if (const auto found = memoria.find(path); found != memoria.end()) {
			return response(found->second);
		}
		return response(empty_body(path));
	}

	portus::FetchResponse embed(const std::string& body) {
		const json::Value request = json::parse(body);
		json::Value::Array embeddings;
		for (const json::Value& input : request.find("input")->as_array()) {
			bool near = false;
			for (const std::string& word : near_words) near = near || input.as_string().find(word) != std::string::npos;
			json::Value::Array vector(1024, json::Value(0.0));
			vector[near ? 0U : 1U] = json::Value(1.0);
			embeddings.emplace_back(std::move(vector));
		}
		json::Value result = json::Value::object();
		result.set("model", *request.find("model"));
		result.set("embeddings", json::Value(std::move(embeddings)));
		return response(json::stringify(result));
	}

	portus::FetchResponse chat_response(const std::string& body) {
		if (!chat) throw Failure("the LLM must not be called");
		json::Value message = json::Value::object();
		message.set("role", "assistant");
		message.set("content", chat(body));
		json::Value result = json::Value::object();
		result.set("message", std::move(message));
		result.set("done", true);
		return response(json::stringify(result));
	}
};

}
