#include "command_parts.hpp"

#include <algorithm>
#include <expected>
#include <format>

#include "calc/expr/functions.hpp"
#include "calc/expr/lexer.hpp"
#include "calc/expr/parentheses.hpp"

namespace calc::cli {

Part piece(std::string_view command, std::size_t begin, std::size_t end) {
    constexpr std::string_view kSpaces = " \t";
    while (begin < end && kSpaces.contains(command[begin])) ++begin;
    while (begin < end && kSpaces.contains(command[end - 1])) --end;
    return {begin, command.substr(begin, end - begin)};
}

expr::Result<std::string> read_functions(std::string_view command, std::size_t begin,
                                         std::size_t end, const expr::Functions& functions,
                                         std::string_view example) {
    constexpr std::string_view kBetweenNames = " \t,";
    std::string digits;
    for (std::size_t pos = begin; pos < end;) {
        const std::size_t start = std::min(command.find_first_not_of(kBetweenNames, pos), end);
        if (start == end) break;
        pos = std::min(command.find_first_of(kBetweenNames, start), end);
        const Part name{start, command.substr(start, pos - start)};
        // Such as "Y12", which the lexer explains
        if (const auto tokens = expr::tokenize(name.text); !tokens) {
            const expr::Span span = tokens.error().span;
            return expr::fail(tokens.error().kind, tokens.error().message,
                              {start + span.begin, start + span.end});
        }
        if (name.text.size() != 2 || !expr::starts_with_function_name(name.text)) {
            return expr::fail(
                expr::ErrorKind::Syntax,
                std::format("Unexpected '{}' (write it as in {})", name.text, example),
                name.span());
        }
        const char digit = name.text[1];
        if (!functions.contains(digit)) {
            return expr::fail(expr::ErrorKind::Syntax, expr::undefined_function_message(digit),
                              name.span());
        }
        if (!digits.contains(digit)) digits += digit;
    }
    if (digits.empty()) {
        for (const auto& [digit, function] : functions) digits += digit;
    }
    return digits;
}

expr::Result<double> read_number(const Part& number, const expr::Context& context) {
    const expr::Result<expr::LineValue> line =
        expr::evaluate_line(expr::close_parentheses(number.text), context);
    if (!line) {
        expr::Error error = line.error();
        if (!error.in_function) {                        // then the place is in the command
            const std::size_t end = number.text.size();  // without the ')' added
            error.span = {number.begin + std::min(error.span.begin, end),
                          number.begin + std::min(error.span.end, end)};
        }
        return std::unexpected(error);
    }
    if (line->store_into || line->as_fraction) {
        return expr::fail(expr::ErrorKind::Syntax,
                          "A number here cannot be stored or shown as a fraction", number.span());
    }
    return line->value;
}

}  // namespace calc::cli
