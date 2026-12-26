// Domain: service-link
#include "wire/service_link.hpp"

#include <chrono>
#include <optional>
#include <stdexcept>
#include <utility>

#include <celeritas/node.hpp>
#include <portus/cbor.hpp>
#include <portus/service_session.hpp>
#include <portus/service_trust.hpp>
#include <portus/tls_mutual.hpp>

namespace gn::wire {
namespace {

constexpr const char* CERNERE = "cernere";

celeritas::Identity make_identity(const std::string& private_key_pem) {
	try {
		return { .certificate_pem = portus::tls_self_signed(private_key_pem), .private_key_pem = private_key_pem };
	} catch (const std::invalid_argument&) {
		throw std::runtime_error("GENIUS_SERVICE_LINK_KEY is not an Ed25519 private key (PEM)");
	}
}

portus::ServiceLinkAnswer send(const celeritas::Peer& cernere, portus::ServiceLinkOperation operation, const std::string& service_auth,
	const portus::Json& params, std::chrono::milliseconds wait) {
	portus::CborEncoded body = portus::cbor_encode(params);
	if (!body.bytes) return { .body = std::nullopt, .reason = portus::to_string(body.failure) };
	celeritas::Answer answer = cernere.call({ .operation = static_cast<std::uint16_t>(operation),
												.contract_version = portus::kServiceLinkVersion,
												.service_auth = service_auth,
												.params = *std::move(body.bytes) },
		wait);
	if (answer.refused) return { .body = std::nullopt, .reason = answer.refused->message };
	return { .body = std::move(answer.body), .reason = std::move(answer.reason) };
}

}

struct ServiceLink::Impl {
	const log::WarningSink log;
	std::string key_sha256;
	portus::ServiceTrust trust;
	std::unique_ptr<celeritas::Node> node;
	std::unique_ptr<portus::ServiceSession> session;

	explicit Impl(ServiceLinkOptions options)
		: log([sink = std::move(options.log)](const std::string& line) { sink("[service-link] " + line); }),
		  trust(OWN_SERVICE, portus::ServicePeer{ .service = CERNERE, .keys = options.config.cernere_keys }) {
		celeritas::Identity identity = make_identity(options.config.private_key_pem);
		key_sha256 = portus::tls_key_sha256(identity.certificate_pem).value();
		celeritas::Node::Started started = celeritas::Node::start({
			.service = OWN_SERVICE,
			.identity = std::move(identity),
			.peer_check = [this](const celeritas::PeerKey& key) { return trust.service_for_key(key.sha256); },
			.verify = [this](const celeritas::Credentials& credentials) { return verify(credentials); },
			.operations = std::move(options.operations),
			.local_name = std::move(options.local_name),
			.workers = options.workers,
			.log = log,
		});
		if (!started.node) throw std::runtime_error("cannot start the service link: " + std::string(celeritas::to_string(started.error)) + " " + started.detail);
		node = std::move(started.node);
		const celeritas::Peer cernere =
			node->peer({ .service = CERNERE, .local_name = std::move(options.cernere_local_name), .url = std::move(options.config.cernere_url) });
		session = std::make_unique<portus::ServiceSession>(trust, portus::ServiceSessionOptions{
			.client_id = std::move(options.config.client_id),
			.client_secret = std::move(options.config.client_secret),
			.key_sha256 = key_sha256,
			.call = [cernere](portus::ServiceLinkOperation operation, const std::string& service_auth, const portus::Json& params,
						std::chrono::milliseconds wait) { return send(cernere, operation, service_auth, params, wait); },
			.changed = [this] { node->recheck_peers(); },
			//利用者に結び付くものを持たず、利用者の証明も受けない
			.cut = {},
			.subject_revoked = {},
			.subject_busy = {},
			.log = log,
		});
		session->start();
	}
	~Impl() { stop(); }
	Impl(const Impl&) = delete;
	Impl& operator=(const Impl&) = delete;

	std::optional<celeritas::Caller> verify(const celeritas::Credentials& credentials) const {
		//どの操作も、利用者の証明を受けない
		if (!credentials.subject_auth.empty()) return std::nullopt;
		if (!trust.accepts({ credentials.service_auth, credentials.connected_service, credentials.connected_key })) return std::nullopt;
		return celeritas::Caller{ .service = credentials.connected_service };
	}

	//Cernere の答えを待っている session がすぐ戻れるように、運ぶ側を先に止める
	void stop() {
		node->stop();
		session->stop();
	}
};

ServiceLink::ServiceLink(ServiceLinkOptions options) : impl_(std::make_unique<Impl>(std::move(options))) {}
ServiceLink::~ServiceLink() = default;
const std::string& ServiceLink::key_sha256() const { return impl_->key_sha256; }
void ServiceLink::stop() { impl_->stop(); }

}
