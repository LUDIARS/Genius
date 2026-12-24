// Domain: persistence-schema
#pragma once
//PostgreSQL の文字列の値 ⇔ C++ の値 (gn::pg の文はどれも text 形式で送り、text 形式で受ける)
//  - 整数は 10 進、浮動小数は往復で同じ値に戻る最短の綴り (std::to_chars)。NaN・無限大は送らない
//  - 受けるときは綴りを厳しく読み、読めなければ std::runtime_error (列の名前を付ける)。NULL を要る列で受けても同じ
#include <cstdint>
#include <optional>
#include <string>

#include <portus/db.hpp>

namespace gn::pg {

std::string int_text(std::int64_t value);
//NaN・無限大なら std::invalid_argument
std::string double_text(double value);

//文の引数。値を持つ文字列を所有し、portus::DbText (string_view) をそこから作る
class Params {
public:
	Params& text(std::string value);
	Params& text(const std::optional<std::string>& value);
	Params& integer(std::int64_t value);
	Params& integer(const std::optional<std::int64_t>& value);
	Params& real(double value);
	Params& null();
	//text[] の配列の綴り ({"a","b"})。"= ANY($n::text[])" で使う (IN ($1, …) は引数の数が Portus の上限 db_max_params に掛かる)
	Params& text_array(const std::vector<std::string>& values);

	std::vector<portus::DbText> views() const;

private:
	std::vector<std::optional<std::string>> values_;
};

//列の値 (column は失敗の文面に出す名前)
const std::string& required_text(const portus::DbRow& row, std::size_t index, const char* column);
std::optional<std::string> optional_text(const portus::DbRow& row, std::size_t index, const char* column);
std::int64_t required_int(const portus::DbRow& row, std::size_t index, const char* column);
std::optional<std::int64_t> optional_int(const portus::DbRow& row, std::size_t index, const char* column);
double required_double(const portus::DbRow& row, std::size_t index, const char* column);
bool required_bool(const portus::DbRow& row, std::size_t index, const char* column);

}
