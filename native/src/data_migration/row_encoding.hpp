// Domain: data-migration
#pragma once
//1 つの値を「PostgreSQL へ送る綴り」と「両側で比べるためのバイト列」にする
//  比べるバイト列は PostgreSQL の *send 関数と同じ形 (int8send・float8send・vector_send・UTF-8・bytea)。綴りの違いに惑わされず、
//  値がビットまで同じかを見る。1 行 = 列ごとに NULL なら 0x00、値なら 0x01 + 長さ (4 バイト、big endian) + バイト列
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace gn::data_migration {

struct EncodedValue {
	std::string text;	//unnest した text から SQL の側で型へ直す綴り (blob は 16 進)
	std::string wire;	//比べるバイト列
};

EncodedValue encode_text(std::string value);	//NUL を含めば std::invalid_argument (PostgreSQL の text は持てない)
EncodedValue encode_integer(std::int64_t value);
EncodedValue encode_real(double value);			//有限でなければ std::invalid_argument
EncodedValue encode_blob(const std::vector<std::uint8_t>& value);
//float32 リトルエンディアンの 1024 次元。長さが違う・有限でない値があれば embedding::EmbeddingError
EncodedValue encode_vector_blob(const std::vector<std::uint8_t>& value);

void append_wire(std::string& row, const std::optional<EncodedValue>& value);
//挿入の順番を行の頭に足す (1 始まり)
void append_ordinal(std::string& row, std::int64_t ordinal);

//PostgreSQL の配列の綴りの 1 要素。NULL は引用符の無い NULL
void append_array_element(std::string& literal, const std::optional<EncodedValue>& value);

}
