#include "calc/session/crc32.hpp"

namespace calc::session {

// Bit by bit, the simplest way to compute a CRC. A lookup table of 256 values would do a
// whole byte per step and be several times faster, but a session file is at most 1 MiB,
// usually a few KB, so the simple version is fast enough (docs/02-architecture.md: measure
// before making code more complex for speed).
std::uint32_t crc32(std::string_view bytes) {
    // 0x04C11DB7 with its 32 bits in reverse order, because this CRC takes the bits of each
    // byte from the lowest to the highest.
    constexpr std::uint32_t kReversedPolynomial = 0xEDB88320;
    std::uint32_t crc = 0xFFFFFFFF;
    for (const char c : bytes) {
        // Through unsigned char, so that a byte such as 0xFF counts as 255, not as -1.
        crc ^= static_cast<std::uint32_t>(static_cast<unsigned char>(c));
        for (int bit = 0; bit < 8; ++bit) {
            // Divide by the polynomial one bit at a time: shift the lowest bit out, and if
            // it was 1, subtract (XOR) the polynomial.
            crc = (crc & 1U) != 0 ? (crc >> 1U) ^ kReversedPolynomial : crc >> 1U;
        }
    }
    return ~crc;
}

}  // namespace calc::session
