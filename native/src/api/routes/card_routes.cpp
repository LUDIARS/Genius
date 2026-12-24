// Domain: http-api
#include <algorithm>

#include "api/dto.hpp"
#include "api/routes/route_support.hpp"
#include "api/routes/routes.hpp"
#include "domain/category.hpp"
#include "services/card_promotion_rejected_error.hpp"

namespace gn::api {
namespace {

using json::Value;

constexpr std::int64_t MAX_CARD_LIST_LIMIT = 500;
constexpr std::size_t MAX_SOURCE_REF_LENGTH = 2000;
constexpr std::array<std::string_view, 2> BOOLEAN_WORDS = { "true", "false" };
constexpr std::array<std::string_view, 2> SORT_FIELDS = { "createdAt", "confidence" };
constexpr std::array<std::string_view, 2> SORT_ORDERS = { "asc", "desc" };

//"true" / "false" の綴りだけを受ける (JS の Boolean("false") は true になるので、真偽値への読み替えはしない)
bool read_flag(InputReader& reader, const Value* value) {
	return value != nullptr && reader.one_of(value, BOOLEAN_WORDS) == "true";
}

cards::CardListFilters read_list_query(const Value& query) {
	InputReader reader;
	cards::CardListFilters filters;
	if (const Value* value = query.find("domain")) filters.domain = reader.one_of(value, domain::CARD_DOMAINS);
	if (const Value* value = query.find("visibility")) filters.visibility = reader.one_of(value, domain::CARD_VISIBILITIES);
	if (const Value* value = query.find("category")) filters.category = reader.text(value, domain::MAX_CATEGORY_NAME_LENGTH);
	if (const Value* value = query.find("tag")) filters.tag = reader.text(value, domain::MAX_CARD_TAG_LENGTH);
	if (const Value* value = query.find("q")) filters.query = reader.text(value, std::nullopt);
	const Page page = read_page(reader, query, MAX_CARD_LIST_LIMIT);
	filters.limit = page.limit;
	filters.offset = page.offset;
	filters.include_superseded = read_flag(reader, query.find("includeSuperseded"));
	filters.include_retired = read_flag(reader, query.find("includeRetired"));
	filters.include_discarded = read_flag(reader, query.find("includeDiscarded"));
	if (const Value* value = query.find("sort")) filters.sort = reader.one_of(value, SORT_FIELDS).value_or("");
	if (const Value* value = query.find("order")) filters.order = reader.one_of(value, SORT_ORDERS).value_or("");
	reader.reject_unknown_keys(query, { "domain", "visibility", "category", "tag", "q", "limit", "offset", "includeSuperseded",
		"includeRetired", "includeDiscarded", "sort", "order" });
	reader.throw_if_failed();
	return filters;
}

std::vector<std::string> read_tags(InputReader& reader, const Value* value) {
	std::vector<std::string> tags;
	if (const auto* items = reader.array(value, 0, domain::MAX_CARD_TAG_COUNT)) {
		for (const Value& item : *items) tags.push_back(reader.text(&item, domain::MAX_CARD_TAG_LENGTH).value_or(""));
		reader.check_size(*items, 0, domain::MAX_CARD_TAG_COUNT);
	}
	return tags;
}

services::ManualCardInput read_manual_card(const Value& body) {
	InputReader reader;
	services::ManualCardInput input;
	if (const Value* object = reader.object(body)) {
		input.domain = reader.one_of(object->find("domain"), domain::CARD_DOMAINS).value_or("");
		input.visibility = reader.one_of(object->find("visibility"), domain::CARD_VISIBILITIES).value_or("");
		if (const Value* value = object->find("category"); value != nullptr && !value->is_null()) {
			input.category = reader.text(value, domain::MAX_CATEGORY_NAME_LENGTH);
		}
		input.situation = reader.text(object->find("situation"), domain::MAX_CARD_TEXT_LENGTH).value_or("");
		input.judgment = reader.text(object->find("judgment"), domain::MAX_CARD_TEXT_LENGTH).value_or("");
		input.rationale = reader.text(object->find("rationale"), domain::MAX_CARD_TEXT_LENGTH).value_or("");
		if (const Value* value = object->find("tags")) input.tags = read_tags(reader, value);
		input.confidence = reader.number(object->find("confidence"), 0, 1).value_or(0);
		if (const Value* value = object->find("sourceRef")) input.source_ref = reader.text(value, MAX_SOURCE_REF_LENGTH);
		if (const Value* value = object->find("sourceTier")) {
			if (value->is_number() && (value->as_number() == 1 || value->as_number() == 2)) input.source_tier = static_cast<int>(value->as_number());
			else reader.fail("Invalid input");
		}
		reader.reject_unknown_keys(*object, { "domain", "visibility", "category", "situation", "judgment", "rationale", "tags", "confidence",
			"sourceRef", "sourceTier" });
	}
	reader.throw_if_failed();
	return input;
}

struct PatchRequest {
	domain::CardPatch patch;
	std::string changed_by = "api";
};

PatchRequest read_patch(const Value& body) {
	InputReader reader;
	PatchRequest request;
	domain::CardPatch& patch = request.patch;
	if (const Value* object = reader.object(body)) {
		if (const Value* value = object->find("domain")) patch.domain = reader.one_of(value, domain::CARD_DOMAINS);
		if (const Value* value = object->find("visibility")) patch.visibility = reader.one_of(value, domain::CARD_VISIBILITIES);
		if (const Value* value = object->find("category")) {
			patch.category.emplace(value->is_null() ? std::nullopt : reader.text(value, domain::MAX_CATEGORY_NAME_LENGTH));
		}
		if (const Value* value = object->find("situation")) patch.situation = reader.text(value, domain::MAX_CARD_TEXT_LENGTH);
		if (const Value* value = object->find("judgment")) patch.judgment = reader.text(value, domain::MAX_CARD_TEXT_LENGTH);
		if (const Value* value = object->find("rationale")) patch.rationale = reader.text(value, domain::MAX_CARD_TEXT_LENGTH);
		if (const Value* value = object->find("tags")) patch.tags = read_tags(reader, value);
		if (const Value* value = object->find("confidence")) patch.confidence = reader.number(value, 0, 1);
		if (const Value* value = object->find("supersededBy")) {
			patch.superseded_by.emplace(value->is_null() ? std::nullopt : reader.text(value, std::nullopt));
		}
		//退役は意図 (true = 退役、false = 戻す) で受ける。時刻はサーバが付けるので、呼び出し側は遡らせられない
		if (const Value* value = object->find("retired")) patch.retired = reader.boolean(value);
		if (const Value* value = object->find("changedBy")) request.changed_by = reader.one_of(value, domain::CARD_CHANGE_ORIGINS).value_or("");
		reader.reject_unknown_keys(*object, { "domain", "visibility", "category", "situation", "judgment", "rationale", "tags", "confidence",
			"supersededBy", "retired", "changedBy" });
		const bool changes = std::ranges::any_of(object->members(), [](const json::Member& member) { return member.key != "changedBy"; });
		if (!reader.aborted() && !changes) reader.fail("Patch must change at least one field");
	}
	reader.throw_if_failed();
	return request;
}

template <class T>
Value found_or_null(const std::map<std::string, T>& items, const std::string& id) {
	const auto found = items.find(id);
	return found == items.end() ? Value() : to_json(found->second);
}

Value found_or_null(const std::map<std::string, std::string>& items, const std::string& id) {
	const auto found = items.find(id);
	return found == items.end() ? Value() : Value(found->second);
}

//カードに評価・outcome・席を添えた表示。3 つともまとめて引く (カード 1 枚ごとに引かない)
Value annotated_cards(const ApiServices& services, const std::vector<domain::CloneCard>& cards) {
	std::vector<std::string> ids;
	ids.reserve(cards.size());
	for (const domain::CloneCard& card : cards) ids.push_back(card.id);
	const auto summaries = services.feedback.summaries(ids);
	const auto outcomes = services.outcome.get_many(ids);
	const auto seats = services.seats.seats_of(ids);
	Value::Array out;
	out.reserve(cards.size());
	for (const domain::CloneCard& card : cards) {
		const auto summary = summaries.find(card.id);
		Value item = to_json(card);
		item.set("feedback", to_json(summary == summaries.end() ? domain::CardFeedbackSummary{} : summary->second));
		item.set("outcome", found_or_null(outcomes, card.id));
		item.set("seat", found_or_null(seats, card.id));
		out.push_back(std::move(item));
	}
	return Value(std::move(out));
}

ApiResponse card_not_found() { return error_response("Card not found", 404); }

}

void register_card_routes(ApiRouter& router, const SharedServices& services) {
	router.add("GET", "/api/clone/cards", [services](const ApiRequest& request) {
		const cards::CardListFilters filters = read_list_query(request.query);
		if (filters.category) assert_known_categories(services->categories, { *filters.category });
		Value body = Value::object();
		body.set("cards", annotated_cards(*services, services->cards.list(filters)));
		return json_response(body);
	});

	router.add("GET", "/api/clone/cards/:id", [services](const ApiRequest& request) {
		const std::optional<domain::CloneCard> card = services->cards.get(request.param("id"));
		if (!card) return card_not_found();
		return json_response(annotated_cards(*services, { *card }).as_array().at(0));
	});

	//置き換えの履歴 (spec/feature/operations.md §5)
	router.add("GET", "/api/clone/cards/:id/supersede-chain", [services](const ApiRequest& request) {
		const std::optional<cards::SupersedeChain> chain = services->cards.supersede_chain(request.param("id"));
		if (!chain) return card_not_found();
		Value body = Value::object();
		body.set("card", to_json(chain->card));
		body.set("supersedes", list_json(chain->supersedes));
		body.set("supersededBy", list_json(chain->superseded_by));
		return json_response(body);
	});

	router.add("POST", "/api/clone/cards", [services](const ApiRequest& request) {
		const services::ManualCardInput input = read_manual_card(read_json(request));
		if (input.category) assert_known_categories(services->categories, { *input.category });
		return json_response(to_json(services->cards.create(input)), 201);
	});

	router.add("PATCH", "/api/clone/cards/:id", [services](const ApiRequest& request) {
		const PatchRequest input = read_patch(read_json(request));
		if (input.patch.category && *input.patch.category) assert_known_categories(services->categories, { **input.patch.category });
		try {
			const std::optional<domain::CloneCard> card = services->cards.patch(request.param("id"), input.patch, input.changed_by);
			return card ? json_response(to_json(*card)) : card_not_found();
		} catch (const services::CardPromotionRejectedError& error) {
			return error_response(error.what(), 409);
		}
	});
}

}
