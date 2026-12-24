// Domain: data-migration
//移す値の綴りと、両側で比べるバイト列 (PostgreSQL の *send 関数と同じ形)
#include <cmath>
#include <limits>
#include <string>
#include <vector>

#include "check.hpp"
#include "data_migration/row_encoding.hpp"
#include "embedding/types.hpp"

using namespace gn::data_migration;
using namespace std::string_literals;

GN_TEST("integers and reals become big endian bytes and an exact text form") {
	const auto minus_one = encode_integer(-1);
	GN_CHECK_EQ(minus_one.text, "-1"s);
	GN_CHECK_EQ(minus_one.wire, std::string(8, '\xff'));
	GN_CHECK_EQ(encode_integer(258).wire, "\0\0\0\0\0\0\x01\x02"s);
	const auto half = encode_real(0.5);
	GN_CHECK_EQ(half.text, "0.5"s);
	GN_CHECK_EQ(half.wire, "\x3f\xe0\0\0\0\0\0\0"s);
	GN_CHECK(encode_real(-0.0).wire != encode_real(0.0).wire);
	GN_CHECK_THROWS_WITH(encode_real(std::numeric_limits<double>::infinity()), std::invalid_argument, "");
}

GN_TEST("text with a NUL character is refused because PostgreSQL would cut or reject it") {
	GN_CHECK_EQ(encode_text("日本語").wire, "日本語"s);
	GN_CHECK_THROWS_WITH(encode_text("a\0b"s), std::invalid_argument, "NUL");
}

GN_TEST("blobs are sent as hexadecimal and compared as they are") {
	std::vector<std::uint8_t> bytes;
	bytes.push_back(0);
	bytes.push_back(255);
	const auto blob = encode_blob(bytes);
	GN_CHECK_EQ(blob.text, "00ff"s);
	GN_CHECK_EQ(blob.wire, "\0\xff"s);
}

GN_TEST("vectors follow vector_send and refuse other lengths and values that are not finite") {
	std::vector<std::uint8_t> bytes(4096, 0);
	bytes[2] = 0x80;	//1.0f = 3f800000 (リトルエンディアンで 00 00 80 3f)
	bytes[3] = 0x3f;
	const auto vector = encode_vector_blob(bytes);
	GN_CHECK(vector.text.starts_with("[1,0,0,"));
	GN_CHECK_EQ(vector.wire.size(), std::size_t{ 4 + 4096 });
	GN_CHECK_EQ(vector.wire.substr(0, 9), "\x04\0\0\0\x3f\x80\0\0\0"s);
	bytes[2] = 0xc0;	//7fc00000 は NaN
	bytes[3] = 0x7f;
	GN_CHECK_THROWS_WITH(encode_vector_blob(bytes), gn::embedding::EmbeddingError, "");
	bytes.pop_back();
	GN_CHECK_THROWS_WITH(encode_vector_blob(bytes), gn::embedding::EmbeddingError, "");
}

GN_TEST("rows keep NULL apart from empty text and from the word NULL") {
	std::string row;
	append_ordinal(row, 1);
	append_wire(row, std::nullopt);
	append_wire(row, encode_text(""));
	GN_CHECK_EQ(row, "\x01\0\0\0\x08\0\0\0\0\0\0\0\x01\0\x01\0\0\0\0"s);

	std::string literal;
	append_array_element(literal, std::nullopt);
	append_array_element(literal, encode_text("NULL"));
	append_array_element(literal, encode_text("a\"b\\c,{}"));
	append_array_element(literal, encode_text(""));
	GN_CHECK_EQ(literal, R"({NULL,"NULL","a\"b\\c,{}","")"s);
}

GN_TEST_MAIN()
