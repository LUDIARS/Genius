// Domain: judgment-outcome
#include "runtime/followup_relay_wiring.hpp"

#include <utility>

#include "cards/pg_card_repository.hpp"
#include "outcome/card_outcome_service.hpp"
#include "outcome/create_outcome_followup_relay.hpp"
#include "outcome/outcome_followup_relay.hpp"
#include "outcome/outcome_proposal_service.hpp"
#include "outcome/pg_card_outcome_repository.hpp"
#include "outcome/pg_outcome_followup_repository.hpp"
#include "pg/session.hpp"

namespace gn::runtime {
namespace {

//呼び出しごとに接続を借りて repository を作り、body に渡す
template <class Repository, class Body>
auto with_repository(portus::DbPool& pool, const clock::Clock& clock, Body body) {
	pg::Session session(pool);
	Repository repository(session, clock);
	return body(repository);
}

}

std::unique_ptr<outcome::OutcomeFollowupRelay> create_wired_followup_relay(const config::GeniusConfig& config, portus::DbPool& pool,
	net::Fetch fetch, clock::Clock clock, log::WarningSink warning_sink) {
	using Followups = outcome::PgOutcomeFollowupRepository;
	outcome::OutcomeFollowupRelayWiring wiring{
		.followups = {
			.list_due = [&pool, clock](const outcome::FollowupWindow& window, std::int64_t limit) {
				return with_repository<Followups>(pool, clock, [&](Followups& followups) { return followups.list_due(window, limit); });
			},
			.mark_asked = [&pool, clock](const std::string& card_id, const std::string& message_id) {
				with_repository<Followups>(pool, clock, [&](Followups& followups) { followups.mark_asked(card_id, message_id); });
			},
			.find_by_discord_message_id = [&pool, clock](const std::string& message_id) {
				return with_repository<Followups>(pool, clock, [&](Followups& followups) { return followups.find_by_discord_message_id(message_id); });
			},
			.mark_answered = [&pool, clock](const std::string& card_id) {
				with_repository<Followups>(pool, clock, [&](Followups& followups) { followups.mark_answered(card_id); });
			},
			.earliest_outstanding_asked_at = [&pool, clock] {
				return with_repository<Followups>(pool, clock, [](Followups& followups) { return followups.earliest_outstanding_asked_at(); });
			},
		},
		.card_by_id = [&pool, clock](const std::string& id) {
			pg::Session session(pool);
			return cards::PgCardRepository(session, { .id_factory = {}, .clock = clock }).get_by_id(id);
		},
		.record_outcome = [&pool, clock](const std::string& card_id, const domain::RecordOutcomeInput& input, const std::string& via) {
			pg::Session session(pool);
			cards::PgCardRepository cards(session, { .id_factory = {}, .clock = clock });
			outcome::PgCardOutcomeRepository outcomes(session, clock);
			(void)outcome::CardOutcomeService(cards, outcomes).record(card_id, input, via);
		},
		.fetch = std::move(fetch),
		.clock = clock,
		.warning_sink = std::move(warning_sink),
	};
	if (config.outcome.lifelog.enabled && config.sources.memoria_base_url) {
		using Proposals = outcome::OutcomeProposalService;
		wiring.proposals = outcome::OutcomeProposalPorts{
			.get = [&pool, clock](const std::string& card_id) {
				return with_repository<Proposals>(pool, clock, [&](Proposals& proposals) { return proposals.get(card_id); });
			},
			.decide = [&pool, clock](const std::string& card_id, const domain::OutcomeProposalDecision& decision) {
				with_repository<Proposals>(pool, clock, [&](Proposals& proposals) { (void)proposals.decide(card_id, decision); });
			},
		};
	}
	return outcome::create_outcome_followup_relay(config, std::move(wiring));
}

}
