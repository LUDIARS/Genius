// Domain: session-discard
#include "ingest/ended_session_distiller.hpp"

#include <utility>

#include "domain/discard.hpp"
#include "ingest/unanswered_tail.hpp"
#include "readers/claude_session_origin.hpp"

namespace gn::ingest {
namespace {

readers::SourceDocument with_content(const readers::SourceDocument& document, readers::SourceDocumentContent content) {
	readers::SourceDocument copy{
		.descriptor = document.descriptor,
		.source_ref = document.source_ref,
		.title = document.title,
		.content = std::move(content),
		.metadata = document.metadata,
	};
	return copy;
}

}

EndedSessionDistiller::EndedSessionDistiller(EndedSessionDistillerOptions options)
	: inner_(options.inner), sessions_(options.sessions),
	  warn_(options.warning_sink ? std::move(options.warning_sink) : log::stderr_warning_sink()) {}

distill::DistillationResult EndedSessionDistiller::distill(const readers::SourceDocument& document) {
	const json::Value* session_id = document.metadata.is_object() ? document.metadata.find(readers::CONCORDIA_SESSION_ID_METADATA_KEY) : nullptr;
	if (session_id == nullptr || !session_id->is_string()) return inner_.distill(document);

	const auto tail = find_unanswered_tail(document.content);
	if (!tail) return inner_.distill(document);

	const sessions::SessionEndState session = sessions_.lookup(session_id->as_string());
	if (session.state != sessions::SESSION_ENDED) {
		if (session.state == sessions::SESSION_UNKNOWN) {
			warn_("[ingest] " + document.source_ref + " ends with an unanswered ask but session " + session_id->as_string()
				+ " could not be confirmed as ended (" + session.reason + "); distilled as usual");
		}
		return inner_.distill(document);
	}

	const std::size_t answered_end = tail->last_user_turn_index ? *tail->last_user_turn_index + 1 : 0;
	const distill::DistillationResult answered = answered_end > 0
		? inner_.distill(with_content(document, slice_turns(document.content, 0, answered_end)))
		: distill::DistillationResult{};
	const distill::DiscardedDistillationResult discarded = inner_.distill_discarded(
		with_content(document, slice_turns(document.content, answered_end, tail->turn_count)), std::string(domain::DISCARD_ENDED_SESSION));
	warn_("[ingest] " + document.source_ref + ": session " + session_id->as_string() + " is " + session.status
		+ " with an unanswered ask; " + std::to_string(discarded.cards_discarded) + " card(s) from the unanswered tail stored as discarded");
	return answered;
}

}
