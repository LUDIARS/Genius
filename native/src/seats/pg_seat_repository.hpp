// Domain: judgment-outcome
#pragma once
//席と席の提案 (card_seats / card_seat_proposals) の永続化の PostgreSQL 版 (src/seats/seat-repository.ts の移植、
//spec/feature/judgment-outcome.md §4、W4b-1)。判定と規則は持たない
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "clock/now_ms.hpp"
#include "domain/seat.hpp"
#include "pg/session.hpp"

namespace gn::seats {

//提案の対象のカード (判定へ渡す本文と、外へ出してよいかを決める visibility だけ)
struct UnclassifiedCardRow {
	std::string id;
	std::string situation;
	std::string judgment;
	std::string visibility;
};

//「既存のカードの 9 割に席」(バックログ S1-4) の進み具合
struct SeatCoverage {
	std::int64_t active_cards = 0;		//active なカードの総数
	std::int64_t seated = 0;			//席が確定している active なカード
	std::int64_t confirmed_no_seat = 0;	//「席なし」を人間が確定した active なカード
	std::int64_t pending_proposals = 0;	//確定を待つ提案

	bool operator==(const SeatCoverage&) const = default;
};

class PgSeatRepository {
public:
	explicit PgSeatRepository(pg::Session& session, clock::Clock clock = {});

	//提案の対象: 席も提案も無い active なカード (古い順)。limit が 1 以上の安全な整数でなければ std::out_of_range
	std::vector<UnclassifiedCardRow> list_unclassified(std::int64_t limit);
	//提案を記録する。既に提案があれば何もせず false (人の確定を上書きしない)
	bool insert_proposal(const std::string& card_id, const std::optional<std::string>& seat, double confidence);
	std::optional<domain::SeatProposal> get_proposal(const std::string& card_id);
	//status = null は全件。古い順
	std::vector<domain::SeatProposal> list_proposals(const std::optional<std::string>& status, std::int64_t limit, std::int64_t offset);
	//提案の確定 / 却下とカードの席を 1 つの transaction で書く。提案がもう proposed でなければ std::runtime_error (何も書かない)
	void apply_decision(const std::string& card_id, const std::string& status, const std::optional<std::string>& decided_seat,
		const std::optional<std::string>& card_seat, const std::string& decided_by);
	std::optional<domain::CardSeat> get_seat(const std::string& card_id);
	//一覧表示用の一括取得。席の無いカードは結果に入らない
	std::map<std::string, std::string> seats_of(const std::vector<std::string>& card_ids);
	SeatCoverage coverage();

private:
	pg::Session& session_;
	clock::Clock clock_;
};

}
