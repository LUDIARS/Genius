// Domain: cards-store
#include "cards/pg_card_row.hpp"

#include "cards/card_row.hpp"
#include "domain/card_schema.hpp"
#include "pg/values.hpp"

namespace gn::cards {

domain::CloneCard map_pg_clone_card_row(const portus::DbRow& row, std::size_t c) {
	domain::CloneCard card;
	card.id = pg::required_text(row, c + 0, "id");
	card.domain = pg::required_text(row, c + 1, "domain");
	card.visibility = pg::required_text(row, c + 2, "visibility");
	card.category = pg::optional_text(row, c + 3, "category");
	card.situation = pg::required_text(row, c + 4, "situation");
	card.judgment = pg::required_text(row, c + 5, "judgment");
	card.rationale = pg::required_text(row, c + 6, "rationale");
	card.tags = decode_tags(pg::required_text(row, c + 7, "tags"), card.id);
	card.source_ref = pg::required_text(row, c + 8, "source_ref");
	card.source_tier = static_cast<int>(pg::required_int(row, c + 9, "source_tier"));
	card.confidence = pg::required_double(row, c + 10, "confidence");
	card.decided_by = pg::optional_text(row, c + 11, "decided_by");
	card.superseded_by = pg::optional_text(row, c + 12, "superseded_by");
	card.retired_at = pg::optional_int(row, c + 13, "retired_at");
	card.discarded_at = pg::optional_int(row, c + 14, "discarded_at");
	const auto reason = pg::optional_text(row, c + 15, "discard_reason");
	if (reason) card.discard_reason = domain::parse_discard_reason(*reason);
	card.created_at = pg::required_int(row, c + 16, "created_at");
	card.updated_at = pg::required_int(row, c + 17, "updated_at");
	return card;
}

}
