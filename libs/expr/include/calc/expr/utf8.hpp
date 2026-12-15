#pragma once

#include <cstddef>
#include <string_view>

namespace calc::expr {

// Reading UTF-8 text one character at a time. The lexer uses it for the symbols besides ASCII
// (rule R1, step 13); the line editor and the error marker in apps/cli use it too.

// How many bytes a UTF-8 character has, from its first byte: 1 to 4, or 0 if the byte cannot
// start a character.
std::size_t utf8_length(unsigned char first_byte);

// True for the second, third or fourth byte of a UTF-8 character (binary 10xxxxxx).
bool is_continuation_byte(char byte);

struct Utf8Char {
    char32_t code_point = 0;
    std::size_t length = 0;  // in bytes
};

// The character that starts at text[i]. Bytes that are not valid UTF-8 give U+FFFD and
// length 1.
Utf8Char decode_utf8(std::string_view text, std::size_t i);

}  // namespace calc::expr
