#include "system_text.hpp"

#include <algorithm>
#include <string>
#include <string_view>
#include <utility>

#include "probability.hpp"
#include "table_maker.hpp"

namespace calc::sheet {
namespace {

std::vector<LinePart> parts_of(std::span<const Token> tokens) {
    std::vector<LinePart> parts;
    for (std::size_t from = 0;;) {
        const std::size_t to = comma_in(tokens, from);
        const std::size_t equals = from + first_sign(tokens.subspan(from), TokenKind::Equals);
        parts.push_back({from, std::min(equals, to), to});
        if (tokens[to].kind == TokenKind::End) return parts;
        from = to + 1;
    }
}

bool has_probability(std::span<const Token> tokens) {
    for (std::size_t k = 0; k + 1 < tokens.size(); ++k) {
        if (probability_at(tokens, k)) return true;
    }
    return false;
}

// Whether this is only a name, or a function such as f(x): then an equation says what it is.
bool is_defined(std::span<const Token> left) {
    const bool function = left.size() == 4 && left[1].kind == TokenKind::Open &&
                          left[2].kind == TokenKind::Word && left[3].kind == TokenKind::Close;
    return (function || left.size() == 1) && left[0].kind == TokenKind::Word;
}

// Whether there are two names without a value in the symbols of the first `count` tokens.
bool has_two_unknowns(std::span<const Symbol> symbols, std::size_t count) {
    std::string_view first;
    for (const Symbol& symbol : symbols) {
        if (symbol.source >= count) break;
        const std::string_view name = symbol.token.text;
        const bool unknown = symbol.token.kind == TokenKind::Word &&
                             (symbol.meaning == Meaning::Unknown ||
                              symbol.meaning == Meaning::Parameter || name == "y");
        if (!unknown || name == first) continue;
        if (!first.empty()) return true;
        first = name;
    }
    return false;
}

}  // namespace

std::size_t comma_in(std::span<const Token> tokens, std::size_t start) {
    int depth = 0;
    std::size_t k = start;
    for (; tokens[k].kind != TokenKind::End; ++k) {
        if (opens(tokens[k].kind)) ++depth;
        if (closes(tokens[k].kind)) --depth;
        if (tokens[k].kind == TokenKind::Comma && depth == 0) break;
    }
    return k;
}

std::vector<LinePart> equations_in(std::span<const Token> tokens) {
    std::vector<LinePart> parts = parts_of(tokens);
    if (std::ranges::count_if(parts, &LinePart::is_equation) < 2 || has_probability(tokens)) {
        parts.clear();
    }
    return parts;
}

bool are_definitions(std::span<const Token> tokens, std::span<const LinePart> equations) {
    std::vector<std::string> names;
    for (const LinePart& part : equations) {
        const std::span<const Token> left = tokens.subspan(part.from, part.equals - part.from);
        if (!part.is_equation() || !is_defined(left) || left[0].text == "x" ||
            left[0].text == "y" || std::ranges::contains(names, left[0].text)) {
            return false;
        }
        names.push_back(left[0].text);
    }
    return std::ranges::none_of(equations, [&](const LinePart& part) {
        const auto right = tokens.subspan(part.equals, part.to - part.equals);
        return std::ranges::any_of(right, [&names](const Token& token) {
            return std::ranges::contains(names, token.text);
        });
    });
}

std::optional<Problem> equations_in_other_signs(std::span<const Token> tokens,
                                                std::string_view text) {
    const std::size_t end = tokens.size() - 1;
    const std::size_t equals = first_sign(tokens, TokenKind::Equals);
    if (equals == 0 || equals >= end) return std::nullopt;
    const auto written_as = [&](std::string message, std::string instead) {
        return Problem{.message = std::move(message),
                       .from = tokens[0].from,
                       .to = tokens[end - 1].to,
                       .instead = std::move(instead)};
    };

    if (tokens[0].kind == TokenKind::OpenBracket) {
        int depth = 0;
        std::size_t close = end;  // of this bracket
        bool is_list = false;
        for (std::size_t k = 0; k < end; ++k) {
            const TokenKind kind = tokens[k].kind;
            if (opens(kind)) ++depth;
            if (closes(kind) && --depth == 0 && close == end) close = k;
            if (k < equals && (kind == TokenKind::Comma || kind == TokenKind::Semicolon)) {
                is_list = true;
            }
        }
        // In the app, the = closes the bracket: [x + y] = 5, x − y = 1]
        const bool on_the_left = close + 1 == equals && !is_list;
        if (close + 1 < end && !on_the_left) return std::nullopt;  // [1, 2] = L
        const std::size_t inside_to = close < end ? tokens[close].from : tokens[end - 1].to;
        std::string written(trimmed_cell(text.substr(tokens[0].to, inside_to - tokens[0].to)));
        if (on_the_left) {
            const std::size_t last = depth < 0 && closes(tokens[end - 1].kind) ? end - 2 : end - 1;
            written += text.substr(tokens[close].to, tokens[last].to - tokens[close].to);
        }
        return written_as("Equations are written without brackets", std::move(written));
    }

    std::string written;
    std::size_t from = 0;  // what comes next in the text
    int depth = 0;
    bool has_comma = false;
    for (std::size_t k = 0; k + 1 < end; ++k) {
        if (opens(tokens[k].kind)) ++depth;
        if (closes(tokens[k].kind)) --depth;
        if (tokens[k].kind == TokenKind::Comma && depth == 0 && tokens[k + 1].text != "and") {
            has_comma = true;
        }
        if (depth != 0 || k < equals || tokens[k].kind != TokenKind::Word ||
            tokens[k].text != "and") {
            continue;
        }
        const std::span<const Token> behind = tokens.subspan(k);
        const bool has_range =
            !has_comma && std::ranges::any_of(behind, is_comparison, &Token::kind);
        if (!has_range && first_sign(behind, TokenKind::Equals) >= end - k) continue;
        written += trimmed_cell(text.substr(from, tokens[k].from - from));
        written += tokens[k - 1].kind == TokenKind::Comma ? " " : ", ";  // x + y = 5, and
        from = tokens[k].to;
    }
    if (written.empty()) return std::nullopt;
    written += trimmed_cell(text.substr(from));
    return written_as("Write a comma, not and", std::move(written));
}

bool is_in_rows(std::span<const Token> tokens, std::span<const Symbol> symbols) {
    if (const std::vector<LinePart> equations = equations_in(tokens); !equations.empty()) {
        return !are_definitions(tokens, equations);
    }
    const LinePart first = parts_of(tokens).front();
    if (tokens[first.to].kind == TokenKind::End || !first.is_equation() ||
        is_defined(tokens.first(first.equals)) || has_probability(tokens)) {
        return false;
    }
    const bool has_range = std::ranges::any_of(tokens.subspan(first.to), [](const Token& token) {
        return is_comparison(token.kind) || token.kind == TokenKind::Tilde;
    });
    return !has_range && !number_with_comma(tokens, first.to) &&
           has_two_unknowns(symbols, first.to);
}

}  // namespace calc::sheet
