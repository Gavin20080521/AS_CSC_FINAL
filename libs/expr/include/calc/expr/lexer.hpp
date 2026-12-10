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
    End
};

struct Token {
    TokenKind kind;
    Span span;         // where the token is in the input; for a Name, its text
    double value = 0;  // only used when kind == TokenKind::Number
};

// Splits one line of input into tokens, following rules R1-R6 in docs/01-requirements.md,
// section 3.1. On success the last token is always End. On failure, returns the first error
// found.
Result<std::vector<Token>> tokenize(std::string_view input);

}  // namespace calc::expr
