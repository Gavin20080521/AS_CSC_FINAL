#include "calc/expr/utf8.hpp"

namespace calc::expr {

std::size_t utf8_length(unsigned char first_byte) {
    if (first_byte < 0x80) return 1;
    if (first_byte >= 0xC2 && first_byte <= 0xDF) return 2;
    if (first_byte >= 0xE0 && first_byte <= 0xEF) return 3;
    if (first_byte >= 0xF0 && first_byte <= 0xF4) return 4;
    return 0;  // a continuation byte, or a byte that UTF-8 never uses
}

bool is_continuation_byte(char byte) { return (static_cast<unsigned char>(byte) & 0xC0) == 0x80; }

Utf8Char decode_utf8(std::string_view text, std::size_t i) {
    constexpr Utf8Char kInvalid{0xFFFD, 1};
    const auto first = static_cast<unsigned char>(text[i]);
    const std::size_t length = utf8_length(first);
    if (length == 0 || i + length > text.size()) return kInvalid;
    if (length == 1) return {first, 1};
    // The first byte holds the top 5, 4 or 3 bits of the code point; each other byte, 6 more.
    auto code_point = static_cast<char32_t>(first & (0x7Fu >> length));
    for (std::size_t k = 1; k < length; ++k) {
        if (!is_continuation_byte(text[i + k])) return kInvalid;
        code_point = (code_point << 6) | (static_cast<unsigned char>(text[i + k]) & 0x3Fu);
    }
    // A longer form than the code point needs (such as E0 80 80 for U+0000), a UTF-16
    // surrogate, or a code point beyond U+10FFFF: not valid.
    if ((length == 3 && code_point < 0x800) || (length == 4 && code_point < 0x10000) ||
        (code_point >= 0xD800 && code_point <= 0xDFFF) || code_point > 0x10FFFF) {
        return kInvalid;
    }
    return {code_point, length};
}

}  // namespace calc::expr
