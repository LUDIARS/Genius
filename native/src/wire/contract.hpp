// Domain: service-link
//@spec サービス間の接続
#pragma once
//Genius の契約の番号と、1 回だけ答える操作の組み立て (spec/interface/service-link.md「番号」)
//  契約の番号 0x07 は、AIFormat の台帳に載るまでの仮の割り当て
#include <cstddef>
#include <cstdint>
#include <functional>
#include <stdexcept>
#include <string>
#include <vector>

#include <celeritas/chain_service.hpp>
#include <celeritas/operation.hpp>
#include <portus/json.hpp>

#include "log/warning_sink.hpp"

namespace gn::wire {

inline constexpr std::uint16_t CONTRACT_VERSION = 1;

enum class OperationNumber : std::uint16_t {
	card_search = 0x0701,
	service_stats_read = 0x0702,
	ingest_run = 0x0703,
};

enum class ErrorCode : std::uint16_t {
	version_unsupported = 0x0701,
	unauthenticated = 0x0702,
	forbidden = 0x0703,
	invalid_argument = 0x0704,
	busy = 0x0705,
	internal = 0x0706,
	embedding_unavailable = 0x0707,
	source_not_configured = 0x0708,
	ingest_busy = 0x0709,
};

//要求を断る。文面には、カードと文書の本文、絶対 path、模型の出力を入れない
class Refused : public std::runtime_error {
public:
	Refused(ErrorCode number, bool try_again, const std::string& message) : std::runtime_error(message), code(number), retryable(try_again) {}
	const ErrorCode code;
	const bool retryable;
};

celeritas::ContractErrors contract_errors();
celeritas::Refusal to_refusal(const Refused& refused);
//service が callers に無ければ FORBIDDEN を投げる
void require_caller(const celeritas::Request& request, const std::vector<std::string>& callers);
//同じ要求を前に受け付けたチェーンがある。台帳がそのチェーンで答えるので、今の状態では断らない
bool is_known_chain(const celeritas::Request& request, const celeritas::ChainService::Advance& advance);

struct SingleCall {
	OperationNumber number;
	std::vector<std::string> callers;	//使う相手。ほかのサービスは FORBIDDEN
	std::size_t at_once;				//同時に進める数。超えたら BUSY
	//params (map) を読んで答える。働き手の糸から同時に呼ばれる。Refused のほかの例外は INTERNAL になり、文面は記録にだけ出す
	std::function<portus::Json(const portus::Json& params)> answer;
};

celeritas::Operation single_call(SingleCall call, log::WarningSink log);

}
