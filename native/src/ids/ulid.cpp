// Domain: native-foundation
#include "ids/ulid.hpp"

#include <stdexcept>

#include <portus/crypto.hpp>

#include "clock/now_ms.hpp"

namespace gn::ids {
namespace {

constexpr char ENCODING[] = "0123456789ABCDEFGHJKMNPQRSTVWXYZ";
constexpr std::int64_t MAX_TIME = (std::int64_t{ 1 } << 48) - 1;

}

std::string ulid_at(std::int64_t epoch_ms, const std::string& random10) {
	if (epoch_ms < 0 || epoch_ms > MAX_TIME) throw std::invalid_argument("ULID time out of range");
	if (random10.size() != 10) throw std::invalid_argument("ULID randomness must be 10 bytes");
	std::string out(26, '0');
	auto time = static_cast<std::uint64_t>(epoch_ms);
	for (int i = 9; i >= 0; --i) {
		out[static_cast<std::size_t>(i)] = ENCODING[time % 32];
		time /= 32;
	}
	//80 bit を 5 bit ずつ 16 文字に
	std::uint64_t buffer = 0;
	int bits = 0;
	std::size_t pos = 10;
	for (const char c : random10) {
		buffer = (buffer << 8) | static_cast<unsigned char>(c);
		bits += 8;
		while (bits >= 5) {
			bits -= 5;
			out[pos++] = ENCODING[(buffer >> bits) & 31u];
		}
	}
	return out;
}

std::string ulid() { return ulid_at(clock::now_ms(), portus::random_bytes(10)); }

}
