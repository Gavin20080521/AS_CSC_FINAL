#pragma once

#include <string_view>
#include <vector>

#include "calc/expr/error.hpp"

namespace calc::expr {

enum class TokenKind {
    Number,
    Name,  // a built-in name such as pi or sqrt, or a single letter (rule R6)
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

struct Token {
    TokenKind kind;
    Span span;         // where the token is in the input; for a Name, its text
    double value = 0;  // only used when kind == TokenKind::Number
};

// Splits one line of input into tokens, following rules R1-R6 and S8 in
// docs/01-requirements.md, section 3.1, and >Frac (step 11). On success the last token is
// always End. On failure, returns the first error found.
Result<std::vector<Token>> tokenize(std::string_view input);

}  // namespace calc::expr
