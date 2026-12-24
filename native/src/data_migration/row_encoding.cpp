// Domain: data-migration
//@spec 3. データの移行の道具
#include "data_migration/row_encoding.hpp"

#include <bit>
#include <stdexcept>

#include <portus/crypto.hpp>

#include "embedding/pg_vector_text.hpp"
#include "embedding/vector_codec.hpp"
#include "pg/values.hpp"

namespace gn::data_migration {
namespace {

constexpr int VECTOR_DIMENSION = 1024;

template <class Unsigned>
void append_big_endian(std::string& out, Unsigned value) {
	for (int shift = static_cast<int>(sizeof(Unsigned)) * 8 - 8; shift >= 0; shift -= 8) {
		out += static_cast<char>(static_cast<unsigned char>((value >> shift) & 0xff));
	}
}

template <class Unsigned>
std::string big_endian(Unsigned value) {
	std::string out;
	append_big_endian(out, value);
	return out;
}

void append_field(std::string& row, std::string_view wire) {
	row += '\x01';
	append_big_endian(row, static_cast<std::uint32_t>(wire.size()));
	row += wire;
}

}

EncodedValue encode_text(std::string value) {
	if (value.find('\0') != std::string::npos) throw std::invalid_argument("contains a NUL character, which PostgreSQL text cannot hold");
	EncodedValue out;
	out.wire = value;
	out.text = std::move(value);
	return out;
}

EncodedValue encode_integer(std::int64_t value) {
	return { pg::int_text(value), big_endian(static_cast<std::uint64_t>(value)) };
}

EncodedValue encode_real(double value) {
	return { pg::double_text(value), big_endian(std::bit_cast<std::uint64_t>(value)) };
}

EncodedValue encode_blob(const std::vector<std::uint8_t>& value) {
	EncodedValue out;
	out.wire.assign(value.begin(), value.end());
	out.text = portus::hex(out.wire);
	return out;
}

EncodedValue encode_vector_blob(const std::vector<std::uint8_t>& value) {
	const embedding::Vector vector = embedding::decode_vector(value, VECTOR_DIMENSION);
	EncodedValue out;
	out.text = embedding::pgvector_text(vector, VECTOR_DIMENSION);
	append_big_endian(out.wire, static_cast<std::uint16_t>(VECTOR_DIMENSION));
	append_big_endian(out.wire, std::uint16_t{ 0 });	//vector_send の使っていない 2 バイト
	for (const double element : vector) append_big_endian(out.wire, std::bit_cast<std::uint32_t>(embedding::to_float32(element)));
	return out;
}

void append_wire(std::string& row, const std::optional<EncodedValue>& value) {
	if (value) append_field(row, value->wire);
	else row += '\0';
}

void append_ordinal(std::string& row, std::int64_t ordinal) { append_field(row, big_endian(static_cast<std::uint64_t>(ordinal))); }

void append_array_element(std::string& literal, const std::optional<EncodedValue>& value) {
	literal += literal.empty() ? '{' : ',';
	if (!value) {
		literal += "NULL";
		return;
	}
	literal += '"';
	for (const char c : value->text) {
		if (c == '"' || c == '\\') literal += '\\';
		literal += c;
	}
	literal += '"';
}

}
