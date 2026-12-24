// Domain: distillation
#pragma once
//json-completion のテストで zod のスキーマの代わりに使う検証 (test/distill/json-completion.test.ts のスキーマと同じ形)
//  zod と同じ issue (path と code、enum なら受け付ける値) を同じ順に出す
#include <algorithm>
#include <functional>
#include <string>
#include <vector>

#include "distill/schema_issue.hpp"
#include "json/value.hpp"

namespace gn::test {

using gn::distill::SchemaError;
using gn::distill::SchemaIssue;
using gn::json::Value;

//z.object({ cards: z.array(z.object(<field>: ...)) }) の検証。field の値は check が見る。
//返すのは zod と同じく知らない key を落とした値
inline Value validate_cards(const Value& value, const std::string& field, const std::function<void(const Value*, std::vector<std::string>, std::vector<SchemaIssue>&)>& check) {
	std::vector<SchemaIssue> issues;
	const Value* cards = value.is_object() ? value.find("cards") : nullptr;
	if (!value.is_object()) issues.push_back({ {}, "invalid_type", {} });
	else if (cards == nullptr || !cards->is_array()) issues.push_back({ { "cards" }, "invalid_type", {} });
	else {
		for (std::size_t i = 0; i < cards->as_array().size(); ++i) {
			const Value& card = cards->as_array()[i];
			if (!card.is_object()) issues.push_back({ { "cards", std::to_string(i) }, "invalid_type", {} });
			else check(card.find(field), { "cards", std::to_string(i), field }, issues);
		}
	}
	if (!issues.empty()) throw SchemaError(std::move(issues));
	Value::Array stripped;
	for (const auto& card : cards->as_array()) {
		auto kept = Value::object();
		kept.set(field, *card.find(field));
		stripped.push_back(std::move(kept));
	}
	auto result = Value::object();
	result.set("cards", Value(std::move(stripped)));
	return result;
}

//z.object({ cards: z.array(z.object({ id: z.string() })) })
inline Value id_schema(const Value& value) {
	return validate_cards(value, "id", [](const Value* id, std::vector<std::string> path, std::vector<SchemaIssue>& issues) {
		if (id == nullptr || !id->is_string()) issues.push_back({ std::move(path), "invalid_type", {} });
	});
}

//z.object({ cards: z.array(z.object({ category: z.enum(allowed) })) })
inline std::function<Value(const Value&)> category_schema(std::vector<std::string> allowed) {
	return [allowed](const Value& value) {
		return validate_cards(value, "category", [&](const Value* category, std::vector<std::string> path, std::vector<SchemaIssue>& issues) {
			if (category != nullptr && category->is_string() && std::find(allowed.begin(), allowed.end(), category->as_string()) != allowed.end()) return;
			std::vector<Value> values(allowed.begin(), allowed.end());
			issues.push_back({ std::move(path), "invalid_value", std::move(values) });
		});
	};
}

}
