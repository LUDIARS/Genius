// Domain: judgment-outcome
#pragma once
//S1-4: 既存のカードへ席を提案し、人間の確定を受ける (src/seats/seat-proposal-service.ts の移植、spec/feature/judgment-outcome.md §4、W4b-1)
//  提案は判定 (AI)、確定は人間。このサービスはカードの席を自分では決めない
//  sensitive のカードは local_only として判定へ渡す (C++ 版の判定はどれもローカルだが、呼び出し側の印は Node 版と同じに付ける)
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "cards/pg_card_repository.hpp"
#include "classify/classifier.hpp"
#include "domain/seat.hpp"
#include "seats/pg_seat_repository.hpp"

namespace gn::seats {

struct GenerateSeatProposalsResult {
	std::int64_t scanned = 0;
	std::int64_t proposed = 0;
	std::int64_t failed = 0;

	bool operator==(const GenerateSeatProposalsResult&) const = default;
};

struct SeatProposalServiceOptions {
	PgSeatRepository& seats;
	cards::PgCardRepository& cards;
	//nullptr = 判定の backend が無い。生成だけが使えず、確定・一覧は使える
	classify::Classifier* classifier = nullptr;
	//進み具合の行 (カードの id と席だけ。本文は出さない)。空なら捨てる
	std::function<void(std::string_view)> stdout_sink;
};

//@implements SPEC-GENIUS-SEAT-TAG
class SeatProposalService {
public:
	explicit SeatProposalService(SeatProposalServiceOptions options);

	//席も提案も無い active なカードを limit 枚まで判定して提案を作る。判定が無ければ std::logic_error。
	//1 枚の失敗で残りを止めない (失敗したカードは提案が無いまま残り、次の生成が拾い直す)
	GenerateSeatProposalsResult generate(std::int64_t limit);
	std::vector<domain::SeatProposal> list(const std::optional<std::string>& status, std::int64_t limit, std::int64_t offset);
	//無いカードは cards::CardNotFoundError、discard 済みは cards::CardDiscardedError、
	//提案が無い・確定済みは SeatDecisionConflictError
	domain::SeatProposal decide(const std::string& card_id, const domain::SeatDecision& decision);
	SeatCoverage coverage();
	std::map<std::string, std::string> seats_of(const std::vector<std::string>& card_ids);

private:
	PgSeatRepository& seats_;
	cards::PgCardRepository& cards_;
	classify::Classifier* classifier_;
	std::function<void(std::string_view)> stdout_;
};

}
