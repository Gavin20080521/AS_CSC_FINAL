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
#include "calc/expr/functions.hpp"
#include "calc/expr/utf8.hpp"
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
                const Symbol* after = starting_symbol(input.substr(pos));
                if (after != nullptr && after->ascii == "-") {  // − (U+2212), as in 2e−3
                    message += " (the sign of an exponent is written + or -, as in 2e-3)";
                } else if (input.substr(e).starts_with("exp")) {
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

// R12: the token for a function's name, such as Y1, at `pos`, where the input has Y or y and a
// digit. There are ten of them, so a name with more digits, such as Y12, is an error.
Result<Token> read_function_name(std::string_view input, std::size_t pos) {
    std::size_t end = pos + 1;
    while (end < input.size() && detail::is_digit(input[end])) ++end;
    if (end > pos + 2) {
        return fail(ErrorKind::Syntax,
                    std::format("Unknown function '{}' (the functions are Y1 to Y9 and Y0)",
                                input.substr(pos, end - pos)),
                    {pos, end});
    }
    return Token{TokenKind::Function, {pos, end}};
}

// The error for a '>' or '►' at `pos` that does not start ">Frac" or "►Frac", as in
// "0.75>frac", "0.75 > Frac", "5- >A", "5>3" or "0.75►". `arrow` is the one typed.
std::unexpected<Error> unexpected_arrow(std::string_view input, std::size_t pos,
                                        std::string_view arrow) {
    // As for names (R7): ">frac" or ">FRAC" is >Frac with letters in the wrong case.
    const std::string_view frac = kToFraction.substr(1);  // "Frac"
    const std::string_view letters = input.substr(pos + arrow.size(), frac.size());
    if (same_ignoring_case(letters, frac)) {
        return fail(ErrorKind::Syntax,
                    std::format("Unknown name '{}{}' (names are case-sensitive: did you mean "
                                "'{}{}'?)",
                                arrow, letters, arrow, frac),
                    {pos, pos + arrow.size() + letters.size()});
    }
    // The arrow and >Frac are each one token, so "- >" and "> Frac" are not them.
    if (arrow == ">") {
        return fail(ErrorKind::Syntax,
                    "Unexpected character '>' (write -> or >Frac with no space inside, as in "
                    "5->A or 0.75>Frac)",
                    {pos, pos + 1});
    }
    return fail(ErrorKind::Syntax,
                std::format("Unexpected character '{}' (write {}Frac with no space inside, as "
                            "in 0.75{}Frac)",
                            arrow, arrow, arrow),
                {pos, pos + arrow.size()});
}

// The token for `symbol` at input[pos] (R1, step 13): the same kind as for its ASCII text,
// with a span over the symbol. ► only starts ►Frac, as > only starts >Frac.
Result<Token> symbol_token(std::string_view input, std::size_t pos, const Symbol& symbol) {
    const std::size_t end = pos + symbol.text.size();
    if (symbol.ascii == kStoreArrow) return Token{TokenKind::Store, {pos, end}};  // →
    if (symbol.ascii == kToFraction.substr(0, 1)) {                               // ►
        const std::string_view frac = kToFraction.substr(1);
        if (!input.substr(end).starts_with(frac)) return unexpected_arrow(input, pos, symbol.text);
        return Token{TokenKind::ToFraction, {pos, end + frac.size()}};
    }
    if (is_letter(symbol.ascii.front())) return Token{TokenKind::Name, {pos, end}};  // π, √
    return Token{*operator_kind(symbol.ascii.front()), {pos, end}};                  // ×, ÷, −
}

// "π √ × ÷ − → ►": the symbols that calc accepts besides ASCII, for error messages.
std::string symbol_list() {
    std::string list;
    for (const Symbol& symbol : kSymbols) {
        if (!list.empty()) list += ' ';
        list += symbol.text;
    }
    return list;
}

// R1: the error for the character at `pos`, which is not ASCII and not in kSymbols. It marks
// that one character, such as the snowman in "2☃3".
std::unexpected<Error> unexpected_character(std::string_view input, std::size_t pos) {
    const Utf8Char c = decode_utf8(input, pos);
    const Span span{pos, pos + c.length};
    if (c.length == 1) {  // not valid UTF-8: the message does not repeat the byte
        return fail(ErrorKind::Syntax,
                    std::format("Unexpected byte (code {}): not a UTF-8 character",
                                static_cast<int>(static_cast<unsigned char>(input[pos]))),
                    span);
    }
    if (c.code_point < 0xA0) {  // a control character, U+0080 to U+009F
        return fail(ErrorKind::Syntax,
                    std::format("Unexpected control character (code {})",
                                static_cast<unsigned>(c.code_point)),
                    span);
    }
    std::string message = std::format("Unexpected character '{}'", input.substr(pos, c.length));
    // The full-width forms U+FF01 to U+FF5E, which input methods for Chinese, Japanese and
    // Korean type, are wide copies of the ASCII characters ! to ~: U+FF08 is (.
    if (c.code_point >= 0xFF01 && c.code_point <= 0xFF5E) {
        message += std::format(" (a full-width character: write '{}' instead)",
                               static_cast<char>(c.code_point - 0xFEE0));
    } else {
        message += std::format(" (besides ASCII, only {} are accepted)", symbol_list());
    }
    return fail(ErrorKind::Syntax, message, span);
}

}  // namespace

const Symbol* starting_symbol(std::string_view text) {
    for (const Symbol& symbol : kSymbols) {
        if (text.starts_with(symbol.text)) return &symbol;
    }
    return nullptr;
}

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
        if (starts_with_function_name(input.substr(pos))) {  // R12: before Y is taken as a name
            const Result<Token> function = read_function_name(input, pos);
            if (!function) return std::unexpected(function.error());
            tokens.push_back(*function);
            pos = function->span.end;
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
        if (const Symbol* symbol = starting_symbol(input.substr(pos))) {  // R1, step 13
            const Result<Token> token = symbol_token(input, pos, *symbol);
            if (!token) return std::unexpected(token.error());
            tokens.push_back(*token);
            pos = token->span.end;
            continue;
        }

        // Everything else is an error.
        if (!is_ascii(c)) return unexpected_character(input, pos);  // R1
        const std::size_t end = pos + 1;
        if (c == '.') return fail(ErrorKind::Syntax, "A number cannot be just '.'", {pos, end});
        if (is_control(c)) {
            return fail(ErrorKind::Syntax,
                        std::format("Unexpected control character (code {})",
                                    static_cast<int>(static_cast<unsigned char>(c))),
                        {pos, end});
        }
        if (c == '>') return unexpected_arrow(input, pos, ">");
        if (c == '=') {  // S10: a line such as "Y1=x^2-2" never gets here (find_definition)
            return fail(ErrorKind::Syntax,
                        "Unexpected '=' (it only defines a function, as in Y1=x^2-2; to store a "
                        "number, write 5->A)",
                        {pos, end});
        }
        return fail(ErrorKind::Syntax, std::format("Unexpected character '{}'", c), {pos, end});
    }
    tokens.push_back(Token{TokenKind::End, {input.size(), input.size()}});
    return tokens;
}

}  // namespace calc::expr
