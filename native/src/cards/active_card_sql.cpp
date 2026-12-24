// Domain: cards-store
#include "cards/active_card_sql.hpp"

namespace gn::cards {
namespace {

std::string is_null_condition(std::string_view column, std::string_view alias) {
	const std::string qualifier = alias.empty() ? "" : std::string(alias) + ".";
	return qualifier + std::string(column) + " IS NULL";
}

}

std::string not_superseded_condition(std::string_view alias) { return is_null_condition("superseded_by", alias); }
std::string not_retired_condition(std::string_view alias) { return is_null_condition("retired_at", alias); }
std::string not_discarded_condition(std::string_view alias) { return is_null_condition("discarded_at", alias); }

std::vector<std::string> active_card_conditions(std::string_view alias) {
	return { not_superseded_condition(alias), not_retired_condition(alias), not_discarded_condition(alias) };
}

std::string active_card_clause(std::string_view alias) {
	std::string out;
	for (const auto& condition : active_card_conditions(alias)) out += (out.empty() ? "" : " AND ") + condition;
	return out;
}

}
