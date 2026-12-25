// Domain: native-foundation
#pragma once
//JavaScript の値として扱う JSON (JSON.parse の結果・文書の metadata・frontmatter)
//  オブジェクトの key の並びは JS と同じ: 配列 index の key ("0"〜"4294967294") は数の昇順で先、残りは入れた順。
//  同じ key を入れ直したときは位置を変えずに値だけ替える (JSON.parse の重複 key は後勝ち)。
//  JSON.stringify の書き出しが Node 版とバイトまで揃うのはこの並びを守るため
#include <cstddef>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace gn::json {

struct Member;

class Value {
public:
	using Array = std::vector<Value>;
	using Object = std::vector<Member>;

	//定義は下 (Member が揃ってから)。クラスの中で定義すると MSVC が未完成の Member の vector の破棄を求めて止まる
	Value();	//null
	Value(std::nullptr_t);
	Value(bool value);
	Value(double value);
	Value(int value);
	Value(std::string value);
	Value(const char* value);
	Value(Array value);
	Value(const Value& other);
	Value(Value&& other) noexcept;
	Value& operator=(const Value& other);
	Value& operator=(Value&& other) noexcept;
	~Value();

	static Value object();
	//entries を順に set したものと同じオブジェクト。key の多いオブジェクトを、key の数に比例する手間で作る (読んだ JSON 用)
	static Value object_from(Object entries);

	bool is_null() const { return std::holds_alternative<std::nullptr_t>(data_); }
	bool is_bool() const { return std::holds_alternative<bool>(data_); }
	bool is_number() const { return std::holds_alternative<double>(data_); }
	bool is_string() const { return std::holds_alternative<std::string>(data_); }
	bool is_array() const { return std::holds_alternative<Array>(data_); }
	bool is_object() const { return std::holds_alternative<Object>(data_); }

	//型が違えば std::logic_error (呼び出し側が is_* で確かめてから読む)
	bool as_bool() const;
	double as_number() const;
	const std::string& as_string() const;
	const Array& as_array() const;
	Array& as_array();
	const Object& members() const;

	//オブジェクトの key。無ければ nullptr (オブジェクトでなくても nullptr)
	const Value* find(std::string_view key) const;
	Value* find(std::string_view key);
	//オブジェクトに入れる (上の並びの規則どおり)。オブジェクトでなければ std::logic_error
	void set(std::string key, Value value);

	bool operator==(const Value& other) const;

private:
	std::variant<std::nullptr_t, bool, double, std::string, Array, Object> data_;
};

struct Member {
	std::string key;
	Value value;

	bool operator==(const Member&) const = default;
};

inline Value::Value() = default;
inline Value::Value(std::nullptr_t) {}
inline Value::Value(bool value) : data_(value) {}
inline Value::Value(double value) : data_(value) {}
inline Value::Value(int value) : data_(static_cast<double>(value)) {}
inline Value::Value(std::string value) : data_(std::move(value)) {}
inline Value::Value(const char* value) : data_(std::string(value)) {}
inline Value::Value(Array value) : data_(std::move(value)) {}
inline Value::Value(const Value& other) = default;
inline Value::Value(Value&& other) noexcept = default;
inline Value& Value::operator=(const Value& other) = default;
inline Value& Value::operator=(Value&& other) noexcept = default;
inline Value::~Value() = default;

//JS の配列 index になる key か ("0" または先頭が 0 でない 10 進で 4294967294 以下)
bool is_array_index_key(std::string_view key);

}
