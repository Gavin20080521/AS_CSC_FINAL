#include "calc/expr/lexer.hpp"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstddef>
#include <expected>
#include <format>
#include <optional>
#include <string>
#include <string_view>

#include "calc/expr/builtins.hpp"
#include "decimal.hpp"

namespace calc::expr {
namespace {

bool is_space(char c) { return c == ' ' || c == '\t'; }
bool is_letter(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }
bool is_ascii(char c) { return static_cast<unsigned char>(c) < 0x80; }
bool is_control(char c) { return static_cast<unsigned char>(c) < 0x20 || c == 0x7f; }
char to_lower(char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; }

bool same_ignoring_case(std::string_view a, std::string_view b) {
    return std::ranges::equal(a, b, [](char x, char y) { return to_lower(x) == to_lower(y); });
}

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
        case '^':
            return TokenKind::Caret;
        case '(':
            return TokenKind::LParen;
        case ')':
            return TokenKind::RParen;
        case ',':
            return TokenKind::Comma;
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
        const std::size_t e = pos;
        ++pos;
        if (pos < input.size() && (input[pos] == '+' || input[pos] == '-')) ++pos;
        if (pos == input.size() || !detail::is_digit(input[pos])) {
            std::string message =
                std::format("Incomplete exponent in '{}': write digits after the e, as in 2e5",
                            input.substr(begin, pos - begin));
            // R4 comes before the left-out * (R9): 2e is never 2 times the constant e (R8). When
            // no sign follows the e, say how to write the multiplication that was likely
            // meant: by the constant e, by the function exp, or by the variable E.
            if (pos == e + 1) {
                const std::string_view number = input.substr(begin, e - begin);
                if (input.substr(e).starts_with("exp")) {
                    message += std::format(" ({} times exp(...) is {}*exp(...))", number, number);
                } else if (input[e] == 'e') {
                    message += std::format(" ({} times the constant e is {}*e)", number, number);
                } else {
                    message += std::format(" ({} times the variable E is {}*E)", number, number);
                }
            }
            return fail(ErrorKind::Syntax, message, {begin, pos});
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

// The error for a '>' at `pos` that does not start ">Frac", as in "0.75>frac", "0.75 > Frac",
// "5- >A" or "5>3".
std::unexpected<Error> unexpected_greater_than(std::string_view input, std::size_t pos) {
    // As for names (R7): ">frac" or ">FRAC" is >Frac with letters in the wrong case.
    const std::string_view letters = input.substr(pos + 1, kToFraction.size() - 1);
    if (same_ignoring_case(letters, kToFraction.substr(1))) {
        return fail(ErrorKind::Syntax,
                    std::format("Unknown name '>{}' (names are case-sensitive: did you mean "
                                "'{}'?)",
                                letters, kToFraction),
                    {pos, pos + 1 + letters.size()});
    }
    // The arrow and >Frac are each one token, so "- >" and "> Frac" are not them.
    return fail(ErrorKind::Syntax,
                "Unexpected character '>' (write -> or >Frac with no space inside, as in 5->A "
                "or 0.75>Frac)",
                {pos, pos + 1});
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
        if (is_letter(c)) {
            // R6: the longest built-in name that starts here, with the same case, such as pi
            // in "pie" or exp in "exp(1)"; if there is none, this one letter is a name. So
            // "pie" is pi and e, and "junk" is j, u, n and k. Whether a name is known is up to
            // the parser.
            const BuiltinInfo* builtin = longest_builtin_prefix(input.substr(pos));
            const std::size_t length = builtin != nullptr ? builtin->name.size() : 1;
            tokens.push_back(Token{TokenKind::Name, {pos, pos + length}});
            pos += length;
            continue;
        }
        if (input.substr(pos).starts_with(kStoreArrow)) {  // S8: before - is taken as minus
            tokens.push_back(Token{TokenKind::Store, {pos, pos + kStoreArrow.size()}});
            pos += kStoreArrow.size();
            continue;
        }
        if (input.substr(pos).starts_with(kToFraction)) {  // step 11
            tokens.push_back(Token{TokenKind::ToFraction, {pos, pos + kToFraction.size()}});
            pos += kToFraction.size();
            continue;
        }
        if (const std::optional<TokenKind> kind = operator_kind(c)) {
            tokens.push_back(Token{*kind, {pos, pos + 1}});
            ++pos;
            continue;
        }

        // Everything else is an error.
        std::size_t end = pos + 1;
        if (!is_ascii(c)) {  // R1: point at the whole run of non-ASCII bytes
            while (end < input.size() && !is_ascii(input[end])) ++end;
            return fail(ErrorKind::Syntax,
                        "Only ASCII characters are accepted (use * to multiply and / to divide)",
                        {pos, end});
        }
        if (c == '.') return fail(ErrorKind::Syntax, "A number cannot be just '.'", {pos, end});
        if (is_control(c)) {
            return fail(ErrorKind::Syntax,
                        std::format("Unexpected control character (code {})",
                                    static_cast<int>(static_cast<unsigned char>(c))),
                        {pos, end});
        }
        if (c == '>') return unexpected_greater_than(input, pos);
        return fail(ErrorKind::Syntax, std::format("Unexpected character '{}'", c), {pos, end});
    }
    tokens.push_back(Token{TokenKind::End, {input.size(), input.size()}});
    return tokens;
}

}  // namespace calc::expr
