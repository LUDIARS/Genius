// Domain: service-link
#include "wire/contract.hpp"

#include <algorithm>
#include <atomic>
#include <exception>
#include <memory>
#include <utility>

#include <portus/cbor.hpp>

#include "wire/values.hpp"

namespace gn::wire {
namespace {

constexpr std::uint16_t number(ErrorCode code) { return static_cast<std::uint16_t>(code); }

//同時に進める数の席。座れなければ BUSY
class Seat {
public:
	Seat(std::atomic<std::size_t>& taken, std::size_t limit) : taken_(taken) {
		if (taken_.fetch_add(1) < limit) return;
		--taken_;
		throw Refused(ErrorCode::busy, true, "too many requests of this kind; try again shortly");
	}
	~Seat() { --taken_; }
	Seat(const Seat&) = delete;
	Seat& operator=(const Seat&) = delete;

private:
	std::atomic<std::size_t>& taken_;
};

std::string answer_of(const SingleCall& call, std::atomic<std::size_t>& taken, const celeritas::Request& request) {
	require_caller(request, call.callers);
	const Seat seat(taken, call.at_once);
	portus::CborEncoded body = portus::cbor_encode(call.answer(request.params));
	if (!body.bytes) throw std::runtime_error(std::string("cannot encode the answer: ") + portus::to_string(body.failure));
	return *std::move(body.bytes);
}

}

celeritas::ContractErrors contract_errors() {
	return { .version_unsupported = number(ErrorCode::version_unsupported),
		.unauthenticated = number(ErrorCode::unauthenticated),
		.busy = number(ErrorCode::busy),
		.unavailable = number(ErrorCode::internal) };
}

celeritas::Refusal to_refusal(const Refused& refused) {
	return { .code = number(refused.code), .retryable = refused.retryable, .message = refused.what(), .diagnostics = {} };
}

void require_caller(const celeritas::Request& request, const std::vector<std::string>& callers) {
	if (std::ranges::find(callers, request.caller.service) == callers.end()) {
		throw Refused(ErrorCode::forbidden, false, "the service is not a caller of this operation");
	}
}

bool is_known_chain(const celeritas::Request& request, const celeritas::ChainService::Advance& advance) {
	const portus::ChainContext context = chain_context(request);
	return advance({ request.caller.service, context.chain, context.call }, [](portus::ChainTree&, std::int64_t) {});
}

celeritas::Operation single_call(SingleCall call, log::WarningSink log) {
	const std::uint16_t operation = static_cast<std::uint16_t>(call.number);
	return {
		.number = operation,
		.contract_versions = { CONTRACT_VERSION },
		.errors = contract_errors(),
		.handle = [call = std::move(call), log = std::move(log), taken = std::make_shared<std::atomic<std::size_t>>(0)](
					  celeritas::Request&& request, const celeritas::Reply& reply) {
			try {
				reply.finish(answer_of(call, *taken, request));
			} catch (const Refused& refused) {
				reply.refuse(to_refusal(refused));
			} catch (const std::exception& error) {
				log("[service-link] operation " + std::to_string(request.operation) + " failed: " + error.what());
				reply.refuse({ .code = number(ErrorCode::internal), .retryable = true, .message = "internal error" });
			}
		},
	};
}

}
