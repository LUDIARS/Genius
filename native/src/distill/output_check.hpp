// Domain: distillation
#pragma once
//LLM の出力 (JSON) を zod v4 のスキーマと同じ規則で検証するための部品
//  json-completion は issue の path と code (enum なら受け付ける値も) を失敗の要約と訂正の指示に使うので、
//  zod と同じ issue を同じ順に出す。zod と同じく 1 つの値の検査に落ちても、兄弟の値の検査は続ける。
//  各関数は通れば整えた値を返し、落ちれば issue を積んで std::nullopt を返す
#include <cstddef>
#include <initializer_list>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "distill/schema_issue.hpp"
#include "json/value.hpp"

namespace gn::distill {

using IssuePath = std::vector<std::string>;

IssuePath child_path(const IssuePath& path, std::string_view key);
IssuePath child_path(const IssuePath& path, std::size_t index);

class OutputCheck {
public:
	void add(IssuePath path, std::string code, std::vector<json::Value> values = {});
	bool failed() const { return !issues_.empty(); }
	//issue があれば SchemaError (zod の ZodError) を投げる
	void throw_if_failed();

	//z.object(...)。value が無い (undefined) か object でなければ invalid_type
	const json::Value* object(const json::Value* value, const IssuePath& path);
	//.strict() の知らない key。zod と同じく shape の検査の後で 1 つの unrecognized_keys にまとめる
	void reject_unknown_keys(const json::Value& object, const IssuePath& path, std::initializer_list<std::string_view> known);
	//z.array(...)。要素の検査は呼び出し側
	const json::Value* array(const json::Value* value, const IssuePath& path);
	//z.enum(options)。文字列が options のどれかと完全に一致しなければ invalid_value (受け付ける値を付ける)
	std::optional<std::string> one_of(const json::Value* value, const IssuePath& path, const std::vector<std::string>& options);
	//z.string().trim().min(min).max(max)。長さは JS の trim の後の UTF-16 の単位
	std::optional<std::string> text(const json::Value* value, const IssuePath& path, std::size_t min, std::optional<std::size_t> max);
	//z.boolean()
	std::optional<bool> boolean(const json::Value* value, const IssuePath& path);
	//z.number().min(min).max(max)。有限でない値 (JSON の 1e400 は Infinity になる) は invalid_type
	std::optional<double> number(const json::Value* value, const IssuePath& path, double min, double max);

private:
	std::vector<SchemaIssue> issues_;
};

}
