//カードの service・検索・重複の検出・統計・書き出しの Node 版との突き合わせ (native/tests/tools/services-compat.ts が書いた手順と結果)
//  同じ手順を PostgreSQL の上で動かし、1 手ごとの結果か失敗の文面を比べる。意図した差は 2 つだけ:
//  - 入力の検証の文面 (Node 版は ZodError の一覧、C++ 版は最初の 1 つ。計画書 4.6 の W1c)
//  - 無いカテゴリ (Node 版はトリガーの文面、C++ 版は外部キーの SQLSTATE 23503。計画書 4.6 の PG-a)
//  検索の点は float32 の距離の足し方の差があるので 1e-6 で比べる
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

#include "check.hpp"
#include "domain/validation_error.hpp"
#include "json/parse.hpp"
#include "json/stringify.hpp"
#include "pg/errors.hpp"
#include "query/query_service.hpp"
#include "services/card_service_fixture.hpp"

using namespace gn;
using json::Value;

namespace {

Value expectations() {
	const char* path = std::getenv("GN_SERVICES_COMPAT_JSON");
	if (path == nullptr) throw test::Failure("GN_SERVICES_COMPAT_JSON is not set");
	std::ifstream file(path, std::ios::binary);
	if (!file) throw test::Failure(std::string("cannot open ") + path);
	std::ostringstream text;
	text << file.rdbuf();
	return json::parse(text.str());
}

std::string text_at(const Value& object, const char* key) { return object.find(key)->as_string(); }

std::optional<std::string> optional_text_at(const Value& object, const char* key) {
	const Value* value = object.find(key);
	if (value == nullptr || value->is_null()) return std::nullopt;
	return value->as_string();
}

std::vector<std::string> strings(const Value& value) {
	std::vector<std::string> out;
	for (const auto& item : value.as_array()) out.push_back(item.as_string());
	return out;
}

Value to_value(const std::vector<std::string>& values) {
	Value::Array out;
	for (const auto& value : values) out.emplace_back(value);
	return Value(std::move(out));
}
Value to_value(const std::optional<std::string>& value) { return value ? Value(*value) : Value(); }
Value to_value(std::int64_t value) { return Value(static_cast<double>(value)); }
Value to_value(const std::optional<std::int64_t>& value) { return value ? to_value(*value) : Value(); }

domain::DistilledCard distilled_from(const Value& value) {
	domain::DistilledCard card;
	card.domain = text_at(value, "domain");
	card.visibility = text_at(value, "visibility");
	card.category = optional_text_at(value, "category");
	card.situation = text_at(value, "situation");
	card.judgment = text_at(value, "judgment");
	card.rationale = text_at(value, "rationale");
	card.tags = strings(*value.find("tags"));
	card.confidence = value.find("confidence")->as_number();
	return card;
}

domain::CreateCardInput input_from(const Value& value) {
	domain::CreateCardInput input;
	static_cast<domain::DistilledCard&>(input) = distilled_from(value);
	input.source_ref = text_at(value, "sourceRef");
	input.source_tier = static_cast<int>(value.find("sourceTier")->as_number());
	input.decided_by = optional_text_at(value, "decidedBy");
	input.discard_reason = optional_text_at(value, "discardReason");
	return input;
}

domain::CardPatch patch_from(const Value& value) {
	domain::CardPatch patch;
	for (const auto& [key, field] : value.members()) {
		if (key == "domain") patch.domain = field.as_string();
		else if (key == "visibility") patch.visibility = field.as_string();
		else if (key == "category") patch.category = optional_text_at(value, "category");
		else if (key == "situation") patch.situation = field.as_string();
		else if (key == "judgment") patch.judgment = field.as_string();
		else if (key == "rationale") patch.rationale = field.as_string();
		else if (key == "tags") patch.tags = strings(field);
		else if (key == "confidence") patch.confidence = field.as_number();
		else if (key == "supersededBy") patch.superseded_by = optional_text_at(value, "supersededBy");
		else if (key == "retired") patch.retired = field.as_bool();
		else throw test::Failure("unknown patch key " + key);
	}
	return patch;
}

Value card_value(const domain::CloneCard& card) {
	Value out = Value::object();
	out.set("id", card.id);
	out.set("domain", card.domain);
	out.set("visibility", card.visibility);
	out.set("category", to_value(card.category));
	out.set("situation", card.situation);
	out.set("judgment", card.judgment);
	out.set("rationale", card.rationale);
	out.set("tags", to_value(card.tags));
	out.set("sourceRef", card.source_ref);
	out.set("sourceTier", card.source_tier);
	out.set("confidence", card.confidence);
	out.set("decidedBy", to_value(card.decided_by));
	out.set("supersededBy", to_value(card.superseded_by));
	out.set("retiredAt", to_value(card.retired_at));
	out.set("discardedAt", to_value(card.discarded_at));
	out.set("discardReason", to_value(card.discard_reason));
	out.set("createdAt", to_value(card.created_at));
	out.set("updatedAt", to_value(card.updated_at));
	return out;
}

Value export_value(const stats::PublicExportCard& card) {
	Value out = Value::object();
	out.set("id", card.id);
	out.set("domain", card.domain);
	out.set("visibility", "public");
	out.set("category", to_value(card.category));
	out.set("situation", card.situation);
	out.set("judgment", card.judgment);
	out.set("rationale", card.rationale);
	out.set("tags", to_value(card.tags));
	out.set("sourceTier", card.source_tier);
	out.set("confidence", card.confidence);
	out.set("createdAt", to_value(card.created_at));
	out.set("updatedAt", to_value(card.updated_at));
	return out;
}

Value stats_value(const stats::CloneStats& stats) {
	Value quadrants = Value::object();
	for (std::size_t i = 0; i < stats.quadrants.size(); ++i) quadrants.set(stats::QUADRANT_NAMES[i], to_value(stats.quadrants[i]));
	Value tiers = Value::object();
	tiers.set("1", to_value(stats.tier1));
	tiers.set("2", to_value(stats.tier2));
	Value out = Value::object();
	out.set("quadrants", std::move(quadrants));
	out.set("tiers", std::move(tiers));
	out.set("lastIngestAt", to_value(stats.last_ingest_at));
	out.set("superseded", to_value(stats.superseded));
	out.set("retired", to_value(stats.retired));
	out.set("discarded", to_value(stats.discarded));
	out.set("active", to_value(stats.active));
	out.set("total", to_value(stats.total));
	out.set("unresolvedIngestFailures", to_value(stats.unresolved_ingest_failures));
	return out;
}

//オブジェクトは key の順を問わず、数は tolerance まで同じか
bool same(const Value& left, const Value& right, double tolerance) {
	if (left.is_number() && right.is_number()) return std::abs(left.as_number() - right.as_number()) <= tolerance;
	if (left.is_array() && right.is_array()) {
		if (left.as_array().size() != right.as_array().size()) return false;
		for (std::size_t i = 0; i < left.as_array().size(); ++i) {
			if (!same(left.as_array()[i], right.as_array()[i], tolerance)) return false;
		}
		return true;
	}
	if (left.is_object() && right.is_object()) {
		if (left.members().size() != right.members().size()) return false;
		for (const auto& [key, value] : left.members()) {
			const Value* other = right.find(key);
			if (other == nullptr || !same(value, *other, tolerance)) return false;
		}
		return true;
	}
	return left == right;
}

//手順の JSON に書いた疎なベクトルを返す
class SparseEmbedder final : public test::FixedEmbedder {
public:
	explicit SparseEmbedder(const Value& embeddings) : embeddings_(embeddings) {}
	std::vector<embedding::Vector> embed(std::span<const std::string> texts) override {
		std::vector<embedding::Vector> vectors;
		for (const auto& text : texts) {
			const Value* sparse = embeddings_.find(text);
			if (sparse == nullptr) throw test::Failure("the Node run never embedded: " + text);
			embedding::Vector vector(test::DIMENSION, 0.0);
			for (const auto& pair : sparse->as_array()) {
				vector.at(static_cast<std::size_t>(pair.as_array().at(0).as_number())) = pair.as_array().at(1).as_number();
			}
			vectors.push_back(std::move(vector));
		}
		return vectors;
	}

private:
	const Value& embeddings_;
};

//"secret" を含む public のカードを sensitive に落とす
class SecretGate final : public distill::PublicCardGate {
public:
	domain::DistilledCard check(const domain::DistilledCard& card) override {
		auto out = card;
		if (card.visibility == "public" && (card.situation + card.judgment).find("secret") != std::string::npos) out.visibility = "sensitive";
		return out;
	}
};

struct Replay : test::PgMigratedSession {
	SparseEmbedder embedder;
	SecretGate gate;
	std::int64_t step = 0;
	int next_id = 0;
	services::CardService service;
	services::PgDistillationCardGateway gateway{ *pool, embedder, service };
	services::PgQueryVectorPort vectors{ *pool, static_cast<int>(test::DIMENSION) };
	query::QueryService queries{ { .embedder = embedder, .vectors = vectors, .query_log = nullptr, .clock = [] { return 0.0; } } };
	stats::PgStatsRepository stats{ session };

	explicit Replay(const Value& embeddings)
		: embedder(embeddings),
		  service({
			  .pool = *pool,
			  .embedder = embedder,
			  .public_card_gate = gate,
			  .id_factory = [this] {
				  const std::string number = std::to_string(++next_id);
				  return "card-" + std::string(3 - number.size(), '0') + number;
			  },
			  .clock = [this] { return step * 1000; },
		  }) {}

	Value list(const Value& filters) {
		cards::CardListFilters in;
		in.domain = optional_text_at(filters, "domain");
		in.visibility = optional_text_at(filters, "visibility");
		in.category = optional_text_at(filters, "category");
		in.tag = optional_text_at(filters, "tag");
		in.query = optional_text_at(filters, "q");
		in.limit = static_cast<std::int64_t>(filters.find("limit")->as_number());
		in.offset = static_cast<std::int64_t>(filters.find("offset")->as_number());
		in.include_superseded = filters.find("includeSuperseded")->as_bool();
		in.include_retired = filters.find("includeRetired")->as_bool();
		in.include_discarded = filters.find("includeDiscarded")->as_bool();
		in.sort = text_at(filters, "sort");
		in.order = text_at(filters, "order");
		Value::Array out;
		for (const auto& card : service.list(in)) out.push_back(card_value(card));
		return Value(std::move(out));
	}

	Value query(const Value& inputs) {
		std::vector<query::QueryInput> in;
		for (const auto& value : inputs.as_array()) {
			auto& input = in.emplace_back();
			input.text = text_at(value, "text");
			input.domain = optional_text_at(value, "domain");
			input.visibility = optional_text_at(value, "visibility");
			if (const Value* categories = value.find("categories")) input.categories = strings(*categories);
			input.k = static_cast<std::int64_t>(value.find("k")->as_number());
		}
		Value::Array out;
		for (const auto& result : queries.query_many(in)) {
			Value::Array found;
			for (const auto& card : result.cards) {
				Value scored = Value::object();
				scored.set("id", card.id);
				scored.set("score", card.score);
				found.push_back(std::move(scored));
			}
			out.emplace_back(std::move(found));
		}
		return Value(std::move(out));
	}

	Value run(const std::string& op, const Value& args) {
		if (op == "save") return card_value(service.save_with_embedding(input_from(*args.find("input"))));
		if (op == "replace") return card_value(service.replace_checked_with_embedding(input_from(*args.find("input")), text_at(args, "id")));
		if (op == "patch") {
			const auto patched = service.patch(text_at(args, "id"), patch_from(*args.find("patch")), text_at(args, "by"));
			return patched ? card_value(*patched) : Value();
		}
		if (op == "mark") {
			service.mark_superseded(text_at(args, "id"), text_at(args, "replacement"));
			return Value();
		}
		if (op == "list") return list(*args.find("filters"));
		if (op == "query") return query(*args.find("inputs"));
		if (op == "duplicate") {
			const auto found = gateway.find_duplicate(distilled_from(*args.find("card")), args.find("threshold")->as_number());
			return found ? Value(found->id) : Value();
		}
		if (op == "stats") return stats_value(stats.get());
		if (op == "export") {
			Value::Array out;
			for (const auto& card : stats.export_public(optional_text_at(args, "category"))) out.push_back(export_value(card));
			return Value(std::move(out));
		}
		if (op == "revisions") {
			Value::Array out;
			for (const auto& revision : service.list_revisions(text_at(args, "id"))) {
				Value value = Value::object();
				value.set("changedFields", to_value(revision.changed_fields));
				value.set("changedBy", revision.changed_by);
				out.push_back(std::move(value));
			}
			return Value(std::move(out));
		}
		if (op == "chain") {
			const auto chain = service.supersede_chain(text_at(args, "id"));
			if (!chain) return Value();
			Value value = Value::object();
			value.set("card", chain->card.id);
			value.set("supersedes", to_value(test::ids_of(chain->supersedes)));
			value.set("supersededBy", to_value(test::ids_of(chain->superseded_by)));
			return value;
		}
		throw test::Failure("unknown op " + op);
	}
};

}

GN_TEST("runs the same card, query, duplicate, stats and export steps as Node") {
	const Value expected = expectations();
	Replay replay(*expected.find("embeddings"));
	const auto& steps = expected.find("steps")->as_array();
	GN_CHECK(steps.size() > 90);
	for (std::size_t i = 0; i < steps.size(); ++i) {
		const auto& step = steps[i];
		const std::string op = text_at(step, "op");
		const Value* node_error = step.find("outcome")->find("error");
		const std::string where = "step " + std::to_string(i + 1) + " " + op + " " + json::stringify(*step.find("args"));
		replay.step = static_cast<std::int64_t>(i + 1);
		try {
			const Value actual = replay.run(op, *step.find("args"));
			if (node_error != nullptr) throw test::Failure(where + ": Node failed with " + node_error->as_string());
			const Value& wanted = *step.find("outcome")->find("value");
			if (!same(actual, wanted, op == "query" ? 1e-6 : 0)) {
				throw test::Failure(where + "\n  actual " + json::stringify(actual) + "\n  node   " + json::stringify(wanted));
			}
		} catch (const test::Failure&) {
			throw;
		} catch (const std::exception& error) {
			if (node_error == nullptr) throw test::Failure(where + ": only the C++ build failed: " + error.what());
			const std::string& message = node_error->as_string();
			const bool same_failure = message.starts_with("[") ? dynamic_cast<const domain::ValidationError*>(&error) != nullptr
				: message == "clone_cards.category must exist in card_categories"
				? dynamic_cast<const pg::StatementRejected*>(&error) != nullptr && std::string(error.what()).find("23503") != std::string::npos
				: message == error.what();
			if (!same_failure) throw test::Failure(where + ": failed with \"" + error.what() + "\", Node with \"" + message + "\"");
		}
	}
}

GN_TEST_MAIN()
