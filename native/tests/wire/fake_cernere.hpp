// Domain: service-link
#pragma once
//サービス間の接続の試験の枠: その場で作って捨てる鍵、登録の一覧を配る偽の Cernere、それを相手にする呼び出し元
//  番号と形は Cernere の spec/interface/service-link.md と同じ。鍵も資格も、この試験の中でだけ使える
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include <openssl/bio.h>
#include <openssl/evp.h>
#include <openssl/pem.h>

#include <celeritas/chain_client.hpp>
#include <celeritas/node.hpp>
#include <portus/cbor.hpp>
#include <portus/crypto.hpp>
#include <portus/json.hpp>
#include <portus/service_session.hpp>
#include <portus/tls_mutual.hpp>
#include <portus/util.hpp>

namespace gn::test {

using portus::Json;

//使い捨ての Ed25519 の鍵
class ThrowawayKey {
public:
	ThrowawayKey() : key_(EVP_PKEY_Q_keygen(nullptr, nullptr, "ED25519"), EVP_PKEY_free) {
		if (!key_) throw std::runtime_error("no key for the test");
	}
	std::string pem() const {
		const std::unique_ptr<BIO, decltype(&BIO_free)> bio(BIO_new(BIO_s_mem()), BIO_free);
		PEM_write_bio_PrivateKey(bio.get(), key_.get(), nullptr, nullptr, 0, nullptr, nullptr);
		std::string out(static_cast<std::size_t>(BIO_pending(bio.get())), '\0');
		(void)BIO_read(bio.get(), out.data(), static_cast<int>(out.size()));
		return out;
	}
	celeritas::Identity identity() const { return { .certificate_pem = portus::tls_self_signed(pem()), .private_key_pem = pem() }; }
	std::string fingerprint() const { return portus::tls_key_sha256(identity().certificate_pem).value(); }
	std::string public_key() const {
		std::string out(32, '\0');
		std::size_t length = out.size();
		EVP_PKEY_get_raw_public_key(key_.get(), reinterpret_cast<unsigned char*>(out.data()), &length);
		return out;
	}
	//PASETO v4.public
	std::string sign(const std::string& message) const {
		const std::string header = "v4.public.";
		const std::string signed_text = le64(4) + piece(header) + piece(message) + piece("") + piece("");
		const std::unique_ptr<EVP_MD_CTX, decltype(&EVP_MD_CTX_free)> context(EVP_MD_CTX_new(), EVP_MD_CTX_free);
		std::string signature(64, '\0');
		std::size_t length = signature.size();
		if (EVP_DigestSignInit(context.get(), nullptr, nullptr, nullptr, key_.get()) != 1
			|| EVP_DigestSign(context.get(), reinterpret_cast<unsigned char*>(signature.data()), &length,
				   reinterpret_cast<const unsigned char*>(signed_text.data()), signed_text.size()) != 1) {
			throw std::runtime_error("cannot sign in the test");
		}
		return header + portus::base64url_encode(message + signature);
	}

private:
	static std::string le64(std::uint64_t value) {
		std::string out;
		for (int i = 0; i < 8; ++i, value >>= 8) out.push_back(static_cast<char>(value & 0xFF));
		return out;
	}
	static std::string piece(const std::string& text) { return le64(text.size()) + text; }

	std::unique_ptr<EVP_PKEY, decltype(&EVP_PKEY_free)> key_;
};

inline std::string unique_name(const std::string& service) {
	static const std::string run = ThrowawayKey().fingerprint().substr(0, 12);
	static std::atomic<int> count{ 0 };
	return service + "-" + run + "-" + std::to_string(++count);
}

inline std::string encoded(const Json& body) { return portus::cbor_encode(body).bytes.value(); }

//genius 1 つだけを相手にする Cernere
class FakeCernere {
public:
	const std::string local_name = unique_name("cernere");
	const std::string client_id = "genius-client";
	const std::string client_secret = "throwaway";

	explicit FakeCernere(std::string genius_key) : genius_key_(std::move(genius_key)) {
		celeritas::NodeOptions options;
		options.service = "cernere";
		options.local_name = local_name;
		options.identity = key_.identity();
		options.peer_check = [this](const celeritas::PeerKey& key) -> std::optional<std::string> {
			if (key.sha256 != genius_key_) return std::nullopt;
			return "genius";
		};
		options.verify = [this](const celeritas::Credentials& credentials) -> std::optional<celeritas::Caller> {
			const bool opening = credentials.operation == static_cast<std::uint16_t>(portus::ServiceLinkOperation::open_session);
			if (credentials.service_auth != (opening ? client_id + ":" + client_secret : "own-token")) return std::nullopt;
			return celeritas::Caller{ .service = credentials.connected_service };
		};
		add(options, portus::ServiceLinkOperation::open_session, [this](const Json&) {
			const std::scoped_lock lock(mutex_);
			++sessions_;
			return Json::object({ { "session", "s1" }, { "token", "own-token" }, { "expiresInMs", 900000 }, { "register", view() } });
		});
		add(options, portus::ServiceLinkOperation::issue_service_auth, [this](const Json& params) {
			return Json::object({ { "token", token("genius", params.at("audience").as_string(), genius_key_) }, { "expiresInMs", 900000 } });
		});
		add(options, portus::ServiceLinkOperation::wait_register, [this](const Json& params) {
			std::unique_lock lock(mutex_);
			const bool changed = wake_.wait_for(lock, std::chrono::milliseconds(300), [&] { return params.at("revision").as_string() != std::to_string(revision_); });
			return changed ? Json::object({ { "register", view() } }) : Json::object();
		});
		auto started = celeritas::Node::start(std::move(options));
		if (!started.node) throw std::runtime_error("fake Cernere: " + started.detail);
		node_ = std::move(started.node);
	}
	~FakeCernere() { node_->stop(); }
	FakeCernere(const FakeCernere&) = delete;
	FakeCernere& operator=(const FakeCernere&) = delete;

	std::string fingerprint() const { return key_.fingerprint(); }

	//genius とつなぐ相手を登録する。もうあれば置き換える
	void allow(const std::string& service, const std::string& key, bool inbound = true, bool outbound = false) {
		change(service, Json::object({ { "service", service }, { "keys", Json::array({ key }) }, { "generation", 1 }, { "inbound", inbound },
							{ "outbound", outbound }, { "scopes", Json::array() } }));
	}
	void revoke(const std::string& service) { change(service, std::nullopt); }

	//subject が audience を呼ぶための資格
	std::string token(const std::string& subject, const std::string& audience, const std::string& key) const {
		const std::int64_t now = portus::now_ms();
		return signer_.sign(Json::object({ { "kind", "service" }, { "sub", subject }, { "aud", audience }, { "cnf", Json::object({ { "spki", key } }) },
			{ "gen", 1 }, { "iat", portus::iso_time(now) }, { "exp", portus::iso_time(now + 900000) } }).dump());
	}
	int sessions() const {
		const std::scoped_lock lock(mutex_);
		return sessions_;
	}

private:
	template <class Answer>
	static void add(celeritas::NodeOptions& options, portus::ServiceLinkOperation operation, Answer answer) {
		options.operations.push_back({ .number = static_cast<std::uint16_t>(operation),
			.contract_versions = { portus::kServiceLinkVersion },
			.errors = { .version_unsupported = 0x0501, .unauthenticated = 0x0502, .busy = 0x0506, .unavailable = 0x0507 },
			.handle = [answer](celeritas::Request&& request, const celeritas::Reply& reply) { reply.finish(encoded(answer(request.params))); } });
	}
	void change(const std::string& service, std::optional<Json> peer) {
		const std::scoped_lock lock(mutex_);
		std::erase_if(peers_, [&](const Json& known) { return known.at("service").as_string() == service; });
		if (peer) peers_.push_back(*std::move(peer));
		++revision_;
		wake_.notify_all();
	}
	Json view() const {
		return Json::object({ { "revision", std::to_string(revision_) },
			{ "signingKeys", Json::array({ Json::object({ { "kid", "v1" }, { "publicKey", portus::base64_encode(signer_.public_key()) } }) }) }, { "peers", peers_ } });
	}

	const ThrowawayKey key_;
	const ThrowawayKey signer_;
	const std::string genius_key_;
	mutable std::mutex mutex_;
	std::condition_variable wake_;
	Json::Array peers_;
	int revision_ = 1;
	int sessions_ = 0;
	std::unique_ptr<celeritas::Node> node_;
};

//genius を呼ぶサービス 1 つ
class Caller {
public:
	const std::string service;
	const ThrowawayKey key;

	Caller(std::string name, std::string genius_key, const std::string& genius_local_name) : service(std::move(name)) {
		celeritas::NodeOptions options;
		options.service = service;
		options.identity = key.identity();
		options.local = false;
		options.peer_check = [genius_key = std::move(genius_key)](const celeritas::PeerKey& peer) -> std::optional<std::string> {
			if (peer.sha256 != genius_key) return std::nullopt;
			return "genius";
		};
		auto started = celeritas::Node::start(std::move(options));
		if (!started.node) throw std::runtime_error("caller: " + started.detail);
		node_ = std::move(started.node);
		genius_ = node_->peer({ .service = "genius", .local_name = genius_local_name });
	}
	~Caller() { node_->stop(); }
	Caller(const Caller&) = delete;
	Caller& operator=(const Caller&) = delete;

	celeritas::Answer call(celeritas::Outgoing request) const { return genius_->call(std::move(request), std::chrono::seconds(20)); }
	//登録が genius に届くまで、つながらないことがある
	celeritas::Answer call_once_known(const celeritas::Outgoing& request) const {
		const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(15);
		while (true) {
			celeritas::Answer answer = call(request);
			if (answer.body || answer.refused || std::chrono::steady_clock::now() > until) return answer;
			std::this_thread::sleep_for(std::chrono::milliseconds(20));
		}
	}

	//チェーンを始め、終わりまで待つ。state・data と、units (道 → 状態、失敗の種類、effect)。断られたら code、終わりが分からなければ lost。
	//progress は封筒が届くたびに呼ばれ、偽を返すと取り消す
	Json follow(std::uint16_t operation, Json params, const std::string& chain, const std::function<std::string()>& auth,
		const std::function<bool(const portus::ChainCall& call)>& progress = {}) const {
		struct State {
			std::mutex mutex;
			std::condition_variable wake;
			bool cancel = false;
			std::optional<Json> outcome;
		};
		const auto state = std::make_shared<State>();
		celeritas::ChainClient client(*genius_, { .first_retry_ms = 20 });
		celeritas::ChainRequest request;
		request.operation = operation;
		request.params = std::move(params);
		request.context.chain = chain;
		request.timing.timeout_ms = 14'400'000;
		request.durable = true;
		request.credentials = [auth](std::uint16_t) { return celeritas::ChainCredentials{ .service_auth = auth() }; };
		celeritas::ChainEvents events;
		events.advanced = [state, progress](const portus::ChainCall& call, const portus::ChainEnvelope&) {
			if (!progress || progress(call)) return;
			const std::scoped_lock lock(state->mutex);
			state->cancel = true;
			state->wake.notify_all();
		};
		events.ended = [state](const portus::ChainCall& call, celeritas::ChainEnd end, const std::optional<celeritas::Refused>& refused) {
			const std::scoped_lock lock(state->mutex);
			state->outcome = outcome_of(call, end, refused);
			state->wake.notify_all();
		};
		const celeritas::ChainClient::Id id = client.start(std::move(request), std::move(events));
		std::unique_lock lock(state->mutex);
		const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(40);
		state->wake.wait_until(lock, until, [&] { return state->outcome.has_value() || state->cancel; });
		if (!state->outcome && state->cancel) {
			lock.unlock();
			client.cancel(id, "no-longer-needed");
			lock.lock();
			state->wake.wait_until(lock, until, [&] { return state->outcome.has_value(); });
		}
		Json out = state->outcome.value_or(Json::object({ { "lost", "no end" } }));
		lock.unlock();
		client.stop();
		return out;
	}

private:
	static Json outcome_of(const portus::ChainCall& call, celeritas::ChainEnd end, const std::optional<celeritas::Refused>& refused) {
		if (end == celeritas::ChainEnd::Refused) return Json::object({ { "code", refused ? static_cast<int>(refused->code) : 0 } });
		if (end != celeritas::ChainEnd::Finished) return Json::object({ { "lost", std::string(celeritas::to_string(end)) } });
		std::map<std::string, std::string> paths;
		for (const auto& [id, unit] : call.units()) paths[id] = unit.name + (unit.key.empty() ? "" : ":" + unit.key);
		Json units = Json::object();
		Json results = Json::object();
		for (const auto& [id, unit] : call.units()) {
			std::string path = paths.at(id);
			for (std::string at = id; at.rfind('.') != std::string::npos;) {
				at.resize(at.rfind('.'));
				//根の名前は省く
				if (at.find('.') != std::string::npos && paths.contains(at)) path = paths.at(at) + "/" + path;
			}
			std::string text = portus::to_string(unit.status);
			if (unit.error) text += " " + unit.error->kind;
			if (unit.effect) text += std::string(" ") + portus::to_string(*unit.effect);
			units.set(path, text);
			if (unit.result) results.set(path, *unit.result);
		}
		return Json::object({ { "state", portus::to_string(call.state()) }, { "data", call.data() ? *call.data() : Json() }, { "units", std::move(units) }, { "results", std::move(results) } });
	}

	std::unique_ptr<celeritas::Node> node_;
	std::optional<celeritas::Peer> genius_;
};

}
