#include "calc/expr/parser.hpp"

#include <cstddef>
#include <format>
#include <optional>
#include <utility>
#include <vector>

#include "calc/expr/lexer.hpp"
#include "calc/expr/limits.hpp"

namespace calc::expr {
namespace {

// A Pratt parser (decision D4 in docs/02-architecture.md). Each infix operator has a
// binding power for its left side and its right side: the higher the number, the more
// tightly the operator holds its operands. Using left < right makes it left-associative,
// so 1-2-3 is (1-2)-3; left > right makes it right-associative, so 2^3^2 is 2^(3^2).
struct BindingPower {
    int left;
    int right;
};

std::optional<BindingPower> infix_binding_power(TokenKind kind) {
    switch (kind) {
        case TokenKind::Plus:
        case TokenKind::Minus:
            return BindingPower{10, 11};
        case TokenKind::Star:
        case TokenKind::Slash:
            return BindingPower{20, 21};
        case TokenKind::Caret:
            return BindingPower{40, 39};
        default:
            return std::nullopt;  // not an infix operator
    }
}

// The operand of a unary minus is parsed with this power, so -2*3 is (-2)*3. ^ binds
// tighter (40), so -2^2 is -(2^2). 2^-3 works too: the - starts the operand after ^.
constexpr int kUnaryMinusPower = 30;

NodeKind binary_node_kind(TokenKind kind) {
    switch (kind) {
        case TokenKind::Plus:
            return NodeKind::Add;
        case TokenKind::Minus:
            return NodeKind::Subtract;
        case TokenKind::Star:
            return NodeKind::Multiply;
        case TokenKind::Caret:
            return NodeKind::Power;
        default:
            return NodeKind::Divide;  // only called for + - * / ^
    }
}

class Parser {
  public:
    Parser(std::string_view input, std::vector<Token> tokens)
        : input_(input), tokens_(std::move(tokens)) {}

    Result<NodePtr> parse_whole_input() {
        if (peek().kind == TokenKind::End) {
            return fail(ErrorKind::Syntax, "The input is empty", peek().span);
        }
        Result<NodePtr> tree = parse_expression(0);
        if (!tree) return tree;
        // S3: the expression must use up the whole input.
        if (peek().kind != TokenKind::End) return unexpected_after_operand();
        return tree;
    }

  private:
    const Token& peek() const { return tokens_[next_]; }

    // Moves to the next token. Never moves past End, which is always the last token.
    const Token& advance() {
        const Token& token = tokens_[next_];
        if (token.kind != TokenKind::End) ++next_;
        return token;
    }

    std::string_view text_of(const Token& token) const {
        return input_.substr(token.span.begin, token.span.end - token.span.begin);
    }

    // Parses an expression whose infix operators bind at least as tightly as `min_power`.
    Result<NodePtr> parse_expression(int min_power) {
        Result<NodePtr> left = parse_operand();
        if (!left) return left;
        while (true) {
            const Token op = peek();
            const std::optional<BindingPower> power = infix_binding_power(op.kind);
            // Stop at anything that is not an infix operator, and at operators that bind
            // more loosely than the caller allows: the caller will handle those.
            if (!power || power->left < min_power) break;
            advance();
            if (Result<void> counted = count_operator(op); !counted) {
                return std::unexpected(counted.error());
            }
            Result<NodePtr> right = parse_expression(power->right);
            if (!right) return right;
            left = make_binary(binary_node_kind(op.kind), std::move(*left), std::move(*right));
        }
        return left;
    }

    // Parses what can start an expression: a number, a unary minus, or a parenthesized
    // expression. Everything else is reported as an error.
    Result<NodePtr> parse_operand() {
        const Token token = peek();
        switch (token.kind) {
            case TokenKind::Number:
                advance();
                return make_number(token.value, token.span);
            case TokenKind::Minus: {
                advance();
                if (Result<void> counted = count_operator(token); !counted) {
                    return std::unexpected(counted.error());
                }
                if (Result<void> entered = enter_nesting(token); !entered) {
                    return std::unexpected(entered.error());
                }
                Result<NodePtr> operand = parse_expression(kUnaryMinusPower);
                leave_nesting();
                if (!operand) return operand;
                const Span span{token.span.begin, (*operand)->span.end};
                return make_negate(std::move(*operand), span);
            }
            case TokenKind::LParen: {
                advance();
                if (Result<void> entered = enter_nesting(token); !entered) {
                    return std::unexpected(entered.error());
                }
                Result<NodePtr> inner = parse_expression(0);
                leave_nesting();
                if (!inner) return inner;
                if (peek().kind == TokenKind::End) {  // S4: point at the unclosed '('
                    return fail(ErrorKind::Syntax, "Missing ')' to close this '('", token.span);
                }
                if (peek().kind != TokenKind::RParen) return unexpected_after_operand();
                const Token close = advance();
                (*inner)->span = Span{token.span.begin, close.span.end};
                return inner;
            }
            case TokenKind::End:  // S5, e.g. "1+" or "("
                return fail(ErrorKind::Syntax, "The expression is incomplete", token.span);
            case TokenKind::Plus:  // S2
                return fail(ErrorKind::Syntax,
                            "Missing a number before '+' (a leading + is not supported)",
                            token.span);
            case TokenKind::Star:
            case TokenKind::Slash:
            case TokenKind::Caret:
            case TokenKind::RParen:  // S5, e.g. "*2", "^2" or "()"
                return fail(ErrorKind::Syntax,
                            std::format("Missing a number before '{}'", text_of(token)),
                            token.span);
        }
        return fail(ErrorKind::Syntax, "Unexpected token", token.span);  // not reached
    }

    // Called when a complete operand is followed by something that cannot come next.
    Result<NodePtr> unexpected_after_operand() const {
        const Token& token = peek();
        if (token.kind == TokenKind::RParen) {  // S4
            return fail(ErrorKind::Syntax, "Unmatched ')'", token.span);
        }
        // A number or '(' right after an operand, such as "1 2" or "2(3+4)" (R9, S3).
        return fail(
            ErrorKind::Syntax,
            std::format("Missing an operator before '{}' (write * to multiply)", text_of(token)),
            token.span);
    }

    Result<void> count_operator(const Token& op) {
        if (++operator_count_ > kMaxOperators) {
            return fail(
                ErrorKind::Limit,
                std::format("Too many operators: at most {} in one expression", kMaxOperators),
                op.span);
        }
        return {};
    }

    Result<void> enter_nesting(const Token& token) {
        if (++depth_ > kMaxNestingDepth) {
            return fail(ErrorKind::Limit,
                        std::format("Too deeply nested: at most {} levels of parentheses "
                                    "and minus signs",
                                    kMaxNestingDepth),
                        token.span);
        }
        return {};
    }

    void leave_nesting() { --depth_; }

    std::string_view input_;
    std::vector<Token> tokens_;
    std::size_t next_ = 0;  // index of the next token to read
    std::size_t depth_ = 0;
    std::size_t operator_count_ = 0;
};

}  // namespace

Result<NodePtr> parse(std::string_view input) {
    Result<std::vector<Token>> tokens = tokenize(input);
    if (!tokens) return std::unexpected(tokens.error());
    Parser parser(input, std::move(*tokens));
    return parser.parse_whole_input();
}

}  // namespace calc::expr
