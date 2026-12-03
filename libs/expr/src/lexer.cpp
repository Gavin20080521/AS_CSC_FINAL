#include "calc/expr/lexer.hpp"

#include <cfloat>
#include <cmath>
#include <cstddef>
#include <format>
#include <optional>

#include "decimal.hpp"

namespace calc::expr {
namespace {

bool is_space(char c) { return c == ' ' || c == '\t'; }
bool is_letter(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_'; }
bool is_ascii(char c) { return static_cast<unsigned char>(c) < 0x80; }
bool is_control(char c) { return static_cast<unsigned char>(c) < 0x20 || c == 0x7f; }

std::optional<TokenKind> operator_kind(char c) {
    switch (c) {
        case '+':
            return TokenKind::Plus;
        case '-':
            return TokenKind::Minus;
        case '*':
            return TokenKind::Star;
        case '/':
            return TokenKind::Slash;
        case '(':
            return TokenKind::LParen;
        case ')':
            return TokenKind::RParen;
        default:
            return std::nullopt;
    }
}

// Reads one number that starts at `begin`, where the input has a digit, or a '.'
// followed by a digit (rules R3, R4 and R5).
Result<Token> read_number(std::string_view input, std::size_t begin) {
    std::size_t pos = begin;
    bool has_nonzero_digit = false;  // in the digits before the exponent
    auto skip_digits = [&] {
        while (pos < input.size() && detail::is_digit(input[pos])) {
            has_nonzero_digit = has_nonzero_digit || input[pos] != '0';
            ++pos;
        }
    };
    // R5: a second '.' (also one right after an exponent) makes the whole run malformed.
    auto malformed = [&] {
        while (pos < input.size() && (detail::is_digit(input[pos]) || input[pos] == '.')) ++pos;
        return fail(ErrorKind::Syntax,
                    std::format("Malformed number '{}'", input.substr(begin, pos - begin)),
                    {begin, pos});
    };

    skip_digits();
    if (pos < input.size() && input[pos] == '.') {
        ++pos;
        skip_digits();
    }
    if (pos < input.size() && input[pos] == '.') return malformed();

    // R4: an e or E right after a number ALWAYS starts an exponent, for every number.
    // So 1e and 2e are both errors; there is no special case for the constant e.
    if (pos < input.size() && (input[pos] == 'e' || input[pos] == 'E')) {
        ++pos;
        if (pos < input.size() && (input[pos] == '+' || input[pos] == '-')) ++pos;
        if (pos == input.size() || !detail::is_digit(input[pos])) {
            return fail(ErrorKind::Syntax,
                        std::format("Incomplete exponent in '{}': write digits after the e, "
                                    "as in 2e5",
                                    input.substr(begin, pos - begin)),
                        {begin, pos});
        }
        while (pos < input.size() && detail::is_digit(input[pos])) ++pos;
        if (pos < input.size() && input[pos] == '.') return malformed();
    }

    const std::string_view text = input.substr(begin, pos - begin);
    const double value = detail::decimal_to_double(text);
    // N2: a number that a double cannot hold at full precision is an error.
    if (std::isinf(value)) {
        return fail(ErrorKind::OutOfRange, std::format("Number is too large: '{}'", text),
                    {begin, pos});
    }
    if ((value == 0 && has_nonzero_digit) || (value != 0 && std::fabs(value) < DBL_MIN)) {
        return fail(ErrorKind::OutOfRange, std::format("Number is too small: '{}'", text),
                    {begin, pos});
    }
    return Token{TokenKind::Number, {begin, pos}, value};
}

}  // namespace

Result<std::vector<Token>> tokenize(std::string_view input) {
    std::vector<Token> tokens;
    std::size_t pos = 0;
    while (pos < input.size()) {
        const char c = input[pos];
        if (is_space(c)) {  // R2: spaces and tabs only separate tokens
            ++pos;
            continue;
        }
        const bool starts_number = detail::is_digit(c) || (c == '.' && pos + 1 < input.size() &&
                                                           detail::is_digit(input[pos + 1]));
        if (starts_number) {
            Result<Token> number = read_number(input, pos);
            if (!number) return std::unexpected(number.error());
            tokens.push_back(*number);
            pos = number->span.end;
            continue;
        }
        if (const std::optional<TokenKind> kind = operator_kind(c)) {
            tokens.push_back(Token{*kind, {pos, pos + 1}});
            ++pos;
            continue;
        }

        // Everything else is an error. Point at the whole run of similar characters.
        std::size_t end = pos + 1;
        if (is_letter(c)) {
            // The first loop has no names yet, so any word is an error. A letter right
            // after a number is also caught here (R9: no implicit multiplication).
            while (end < input.size() && (is_letter(input[end]) || detail::is_digit(input[end]))) {
                ++end;
            }
            return fail(ErrorKind::Syntax,
                        std::format("Unexpected text '{}'", input.substr(pos, end - pos)),
                        {pos, end});
        }
        if (!is_ascii(c)) {  // R1
            while (end < input.size() && !is_ascii(input[end])) ++end;
            return fail(ErrorKind::Syntax,
                        "Only ASCII characters are accepted (use * to multiply and / to divide)",
                        {pos, end});
        }
        if (c == '^')
            return fail(ErrorKind::Syntax, "Powers (^) are not supported yet", {pos, end});
        if (c == '.') return fail(ErrorKind::Syntax, "A number cannot be just '.'", {pos, end});
        if (is_control(c)) {
            return fail(ErrorKind::Syntax,
                        std::format("Unexpected control character (code {})",
                                    static_cast<int>(static_cast<unsigned char>(c))),
                        {pos, end});
        }
        return fail(ErrorKind::Syntax, std::format("Unexpected character '{}'", c), {pos, end});
    }
    tokens.push_back(Token{TokenKind::End, {input.size(), input.size()}});
    return tokens;
}

}  // namespace calc::expr
