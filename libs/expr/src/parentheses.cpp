#include "calc/expr/parentheses.hpp"

#include <algorithm>
#include <cstddef>
#include <span>
#include <vector>

#include "calc/expr/lexer.hpp"

namespace calc::expr {

std::string close_parentheses(std::string_view line) {
    const Result<std::vector<Token>> tokens = tokenize(line);
    if (!tokens) return std::string(line);
    const auto ends_expression = [](const Token& token) {
        return token.kind == TokenKind::End || token.kind == TokenKind::Store ||
               token.kind == TokenKind::ToFraction;
    };
    const auto is_parenthesis = [](const Token& token) {
        return token.kind == TokenKind::LParen || token.kind == TokenKind::RParen;
    };

    // Count the '(' that the expression leaves open.
    std::size_t open = 0;
    std::size_t i = 0;  // the token after the expression
    for (; !ends_expression((*tokens)[i]); ++i) {
        if ((*tokens)[i].kind == TokenKind::LParen) ++open;
        if ((*tokens)[i].kind == TokenKind::RParen) {
            if (open == 0) return std::string(line);  // a ')' too many: an error (S4)
            --open;
        }
    }
    if (open == 0) return std::string(line);
    // Only "->", a variable and >Frac can come after the expression (S8). A parenthesis there,
    // as in "(1->A)", makes the line wrong whatever is added: the error then says why.
    if (std::ranges::any_of(std::span(*tokens).subspan(i), is_parenthesis)) {
        return std::string(line);
    }
    std::string closed(line);
    closed.insert((*tokens)[i - 1].span.end, open, ')');  // right after the expression
    return closed;
}

}  // namespace calc::expr
