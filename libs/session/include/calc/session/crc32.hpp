#pragma once

#include <cstdint>
#include <string_view>

namespace calc::session {

// The CRC-32 of `bytes`: the checksum that zlib, gzip and PNG use (polynomial 0x04C11DB7,
// bits taken from the lowest of each byte, starting value and final XOR 0xFFFFFFFF).
// crc32("123456789") is 0xCBF43926, the published check value of this CRC.
//
// A checksum finds accidental damage: every burst of changed bits up to 32 bits long, and
// any other change with a probability of about 1 - 2^-32. It does not protect against a
// deliberate change, because anyone can compute the new checksum.
std::uint32_t crc32(std::string_view bytes);

}  // namespace calc::session
