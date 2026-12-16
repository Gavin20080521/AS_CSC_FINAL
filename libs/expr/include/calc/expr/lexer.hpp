#pragma once

#include <string_view>
#include <vector>

#include "calc/expr/error.hpp"

namespace calc::expr {

enum class TokenKind {
    Number,
    Name,      // a built-in name such as pi or sqrt, or a single letter (rule R6)
    Function,  // Y1 to Y9 or Y0, with Y or y (rule R12): always 2 bytes, the letter and the digit
    Plus,
    Minus,
    Star,
    Slash,
    Caret,
    LParen,
    RParen,
    Comma,
    Store,       // -> (rule S8): stores the value of the line in the variable after it
    ToFraction,  // >Frac (step 11): shows the value of the line as a fraction
    End
};

// How the store arrow is written: a minus sign and a greater-than sign, with nothing between
// them, like the arrow on the STO key of a TI-84.
inline constexpr std::string_view kStoreArrow = "->";

// How the command that shows a result as a fraction is written, like the Frac command on
// the MATH menu of a TI-84: a greater-than sign, then Frac in this case, with nothing between
// them. It comes at the end of a line, as in 0.75>Frac.
inline constexpr std::string_view kToFraction = ">Frac";

// Rule R1 (step 13): besides ASCII, calc accepts these symbols, as on a TI-84. Each one means
// exactly what its ASCII text means and is one token, like that text, so π is the name pi
// and ×2 at the start of a line is Ans×2 (S7). Its span covers the symbol itself.
struct Symbol {
    std::string_view text;   // in UTF-8
    std::string_view ascii;  // the ASCII text that means the same
};
inline constexpr Symbol kSymbols[] = {
    {"π", "pi"},    // U+03C0
    {"√", "sqrt"},  // U+221A; a ( must follow, as on a TI-84, where √( is one key
    {"×", "*"},     // U+00D7
    {"÷", "/"},     // U+00F7
    {"−", "-"},     // U+2212, the minus sign: not the - on the keyboard (U+002D)
    {"→", "->"},    // U+2192
    {"►", ">"},     // U+25BA; only in ►Frac, as > is only in >Frac
};

// The symbol in kSymbols that `text` starts with, or nullptr.
const Symbol* starting_symbol(std::string_view text);

struct Token {
    TokenKind kind;
    Span span;         // where the token is in the input; for a Name, its text
    double value = 0;  // only used when kind == TokenKind::Number
};

// Splits one line of input into tokens, following rules R1-R6, R12 and S8 in
// docs/01-requirements.md, section 3.1, and >Frac (step 11). On success the last token is
// always End. On failure, returns the first error found. Spans are byte ranges, so a
// symbol such as π takes 2 bytes of the input.
Result<std::vector<Token>> tokenize(std::string_view input);

}  // namespace calc::expr
