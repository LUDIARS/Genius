// Domain: http-api
#pragma once
//HTTP の入力 (JSON の本文とクエリ) の検証。Node 版の zod のスキーマ (src/api/routes/*.ts) と同じ入力を受け、同じ文面で断る
//  zod と同じく、1 つの項目に落ちても残りの項目の検査を続け、文面を見つけた順に "; " でつなぐ (parseOrThrow)。
//  各関数は通れば整えた値を返し、落ちれば文面を積んで nullopt を返す。value が nullptr は「項目が無い」(undefined)
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "json/value.hpp"

namespace gn::api {

//入力の誤り。HTTP では 400 と { "error": what() } になる
class ApiInputError : public std::runtime_error {
public:
	explicit ApiInputError(const std::string& message) : std::runtime_error(message) {}
};

struct IntegerRange {
	std::int64_t min = 0;
	std::optional<std::int64_t> max{};
	bool exclusive_min = false;	//z.positive() (> min)
};

class InputReader {
public:
	//path_fallback を渡すと、文面の頭に at() で示した場所を "場所: " の形で付ける (場所が空なら path_fallback)。
	//応答の契約 (client) と gold の行のように、どこが違うかを文面に出す読み方で使う
	explicit InputReader(std::string path_fallback = {}) : path_fallback_(std::move(path_fallback)) {}
	//いま読んでいる場所 ("cards.0.id")
	void at(std::string path) { path_ = std::move(path); }

	//z.object({...}).strict()。object でなければ文面を積んで nullptr
	const json::Value* object(const json::Value& value);
	//.strict() の知らない key。項目の検査の後で呼ぶ (zod と同じ順)
	void reject_unknown_keys(const json::Value& object, std::initializer_list<std::string_view> known);
	//z.string().trim().min(1).max(max)。長さは JS の trim の後の UTF-16 の単位
	std::optional<std::string> text(const json::Value* value, std::optional<std::size_t> max);
	//z.string().min(min)。trim しない
	std::optional<std::string> string(const json::Value* value, std::size_t min = 0);
	std::optional<std::string> one_of(const json::Value* value, std::span<const std::string_view> options);
	std::optional<bool> boolean(const json::Value* value);
	std::optional<double> number(const json::Value* value, double min, double max);
	std::optional<std::int64_t> integer(const json::Value* value, const IntegerRange& range);
	//z.coerce.number().int()…: 文字列は Number(value) で読む
	std::optional<std::int64_t> coerced_integer(const json::Value* value, const IntegerRange& range);
	//z.array(...).min(min).max(max)。要素の検査は呼び出し側で行い、そのあと check_size を呼ぶ (zod は要素の後に件数を見る)
	const json::Value::Array* array(const json::Value* value, std::size_t min, std::optional<std::size_t> max);
	void check_size(const json::Value::Array& items, std::size_t min, std::optional<std::size_t> max);
	//superRefine・refine・単独の文面。aborted が true なら zod はその前の段で止まっていて、object 全体の refine は走らない
	void fail(const std::string& message, bool aborts = true);
	bool aborted() const { return aborted_; }
	bool failed() const { return !messages_.empty(); }
	//見つけた文面を "; " でつないだもの
	std::string joined() const;
	//文面があれば ApiInputError
	void throw_if_failed() const;

private:
	void wrong_type(std::string_view expected, const json::Value* value);
	std::optional<std::int64_t> checked_integer(double value, const IntegerRange& range);

	std::string path_fallback_;
	std::string path_;
	std::vector<std::string> messages_;
	bool aborted_ = false;
};

//null か「無い」か。z.….nullable().optional() と .default(null) で使う
inline bool is_absent(const json::Value* value) { return value == nullptr; }
inline bool is_null(const json::Value* value) { return value != nullptr && value->is_null(); }

}
