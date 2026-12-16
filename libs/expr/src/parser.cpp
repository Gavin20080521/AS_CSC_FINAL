#include "calc/expr/parser.hpp"

#include <cstddef>
#include <format>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "calc/expr/builtins.hpp"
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

// Why `builtin` cannot be stored into (R8), such as "Cannot store into pi: it is a constant".
std::string cannot_store_into(const BuiltinInfo& builtin) {
    std::string_view reason = "it is a function";
    if (builtin.id == Builtin::Ans) {
        reason = "it is always the last result";
    } else if (builtin.arguments == 0) {
        reason = "it is a constant";
    }
    return std::format("Cannot store into {}: {}", builtin.name, reason);
}

// What the messages about a call say about the function that is called: how it is written, how
// many arguments it takes, and a correct use. For a built-in function, its BuiltinInfo has
// these; for Y1 to Y9 and Y0, they are "Y1", 1 and "Y1(2)".
struct Callee {
    std::string_view name;
    std::size_t arguments;
    std::string_view example;
};

class Parser {
  public:
    // Reads a line to calculate, with the variables that have a value and the functions that
    // are defined: parse_statement().
    Parser(std::string_view input, std::vector<Token> tokens, const Variables& variables,
           const Functions& functions)
        : input_(input),
          tokens_(std::move(tokens)),
          variables_(&variables),
          functions_(&functions) {}
    // Reads the text of a function, which does not depend on them: parse_function_text().
    Parser(std::string_view input, std::vector<Token> tokens)
        : input_(input), tokens_(std::move(tokens)) {}

    // A whole line (S3, S8): an expression, then "->" and a variable if its value is to be
    // stored, then >Frac if it is to be shown as a fraction (step 11), then the end of the line.
    Result<Statement> parse_statement() {
        if (peek().kind == TokenKind::End) {
            return fail(ErrorKind::Syntax, "The input is empty", peek().span);
        }
        Result<NodePtr> expression = parse_expression(0);
        if (!expression) return std::unexpected(expression.error());
        Statement statement{std::move(*expression), std::nullopt, false};
        if (peek().kind == TokenKind::Store) {
            Result<char> variable = parse_store_target();
            if (!variable) return std::unexpected(variable.error());
            statement.store_into = *variable;
        }
        if (peek().kind == TokenKind::ToFraction) {
            const Token fraction = advance();
            if (peek().kind != TokenKind::End) {  // such as ">Frac+1" or ">Frac->A"
                return fail(ErrorKind::Syntax,
                            std::format("Nothing can come after '{}': it ends the line, as in "
                                        "1/3->A>Frac",
                                        text_of(fraction)),
                            rest_of_line());
            }
            statement.as_fraction = true;
        }
        // S3: the expression must use up the whole input.
        if (peek().kind != TokenKind::End) return unexpected_after_operand();
        return statement;
    }

    // The text of a function (S11): one expression, and nothing else.
    Result<NodePtr> parse_function_text() {
        Result<NodePtr> expression = parse_expression(0);
        if (!expression) return expression;
        const Token& next = peek();
        if (next.kind == TokenKind::Store || next.kind == TokenKind::ToFraction) {
            return fail(
                ErrorKind::Syntax,
                std::format("'{}' cannot be part of a function: use it where the function "
                            "is used, as in Y1(2){}",
                            text_of(next),
                            next.kind == TokenKind::Store ? std::format("{}A", text_of(next))
                                                          : std::string(text_of(next))),
                next.span);
        }
        if (next.kind != TokenKind::End) return unexpected_after_operand();
        return expression;
    }

  private:
    // Whether this parser reads the text of a function, and not a line to calculate.
    bool in_function() const { return functions_ == nullptr; }

    const Token& peek() const { return tokens_[next_]; }

    // Moves to the next token. Never moves past End, which is always the last token.
    const Token& advance() {
        const Token& token = tokens_[next_];
        if (token.kind != TokenKind::End) ++next_;
        return token;
    }

    std::string_view text_of(Span span) const {
        return input_.substr(span.begin, span.end - span.begin);
    }
    std::string_view text_of(const Token& token) const { return text_of(token.span); }

    // From the next token to the last one before End: what is left of the line.
    Span rest_of_line() const {
        return Span{peek().span.begin, tokens_[tokens_.size() - 2].span.end};
    }

    // Parses an expression whose infix operators bind at least as tightly as `min_power`.
    Result<NodePtr> parse_expression(int min_power) {
        Result<NodePtr> left = parse_operand();
        if (!left) return left;
        while (true) {
            const Token op = peek();
            // R9 (step 12): where the * is left out, as in 2pi, it binds exactly like a written
            // *, so 1/2A is (1/2)*A, as on a TI-84 (decision 6).
            const bool implicit = multiplies_implicitly();
            const std::optional<BindingPower> power =
                infix_binding_power(implicit ? TokenKind::Star : op.kind);
            // Stop at anything that is not an infix operator, and at operators that bind
            // more loosely than the caller allows: the caller will handle those.
            if (!power || power->left < min_power) break;
            if (!implicit) advance();  // a left-out * has no token to skip
            // A left-out * counts as an operator too. If it is one too many, the error marks
            // the operand after it, such as the B of AB.
            if (Result<void> counted = count_operator(op); !counted) {
                return std::unexpected(counted.error());
            }
            Result<NodePtr> right = parse_expression(power->right);
            if (!right) return right;
            const NodeKind kind = implicit ? NodeKind::Multiply : binary_node_kind(op.kind);
            left = make_binary(kind, std::move(*left), std::move(*right));
        }
        return left;
    }

    // R9 (step 12): whether the next token starts an operand that multiplies the operand just
    // read, with no * between them. A name or '(' always does, as in 2pi, AB, 2sqrt(9), 2Y1(3),
    // 2(3+4) and A(3); a number only right after ')', as in (1+2)3. A number right after a
    // number or a name does not: "2 3" and "A2" stay errors (unexpected_after_operand()).
    bool multiplies_implicitly() const {
        switch (peek().kind) {
            case TokenKind::Name:
            case TokenKind::Function:
            case TokenKind::LParen:
                return true;
            case TokenKind::Number:  // called after an operand, so a token has been read
                return next_ > 0 && tokens_[next_ - 1].kind == TokenKind::RParen;
            default:
                return false;
        }
    }

    // Parses what can start an expression: a number, a name (a constant or a function call),
    // a unary minus, or a parenthesized expression. Everything else is reported as an error.
    Result<NodePtr> parse_operand() {
        const Token token = peek();
        switch (token.kind) {
            case TokenKind::Number:
                advance();
                return make_number(token.value, token.span);
            case TokenKind::Name:
                return parse_name();
            case TokenKind::Function:
                return parse_function_call();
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
            case TokenKind::RParen:
            case TokenKind::Comma:
            case TokenKind::Store:       // S5, e.g. "*2", "^2", "()", "root(,3)" or "1+->A"
            case TokenKind::ToFraction:  // such as "1+>Frac"
                return fail(ErrorKind::Syntax,
                            std::format("Missing a number before '{}'", text_of(token)),
                            token.span);
        }
        return fail(ErrorKind::Syntax, "Unexpected token", token.span);  // not reached
    }

    // A name where an operand is expected: a constant such as pi, Ans, a function call such
    // as sqrt(2), or a variable that has a value (R11). Any other name is an error (R7). In the
    // text of a function, x is the number that the function is used with, and every other
    // letter is a variable, with a value or not (S11).
    Result<NodePtr> parse_name() {
        const std::size_t index = next_;
        const Token name = advance();
        const BuiltinInfo* builtin = find_builtin(text_of(name));
        if (builtin == nullptr) {
            const char letter = text_of(name).front();  // R6: not built in, so one letter
            if (in_function()) {
                if (is_argument(name)) return make_argument(name.span);
                if (const auto right = name_in_other_case(index)) {
                    return did_you_mean(right->letters, right->name);
                }
                return make_variable(letter, name.span);
            }
            if (variables_->contains(letter)) return make_variable(letter, name.span);
            return unknown_name(index);
        }
        if (builtin->id == Builtin::Ans) return make_ans(name.span);  // R10
        if (builtin->arguments == 0) return make_constant(*builtin, name.span);
        if (peek().kind != TokenKind::LParen) {
            return fail(
                ErrorKind::Syntax,
                std::format("Missing '(' after {}, as in {}", builtin->name, builtin->example),
                name.span);
        }
        Result<ParsedCall> call =
            parse_call(name, Callee{builtin->name, builtin->arguments, builtin->example});
        if (!call) return std::unexpected(call.error());
        return make_call(*builtin, std::move(call->arguments), call->span);
    }

    // Y1 to Y9 or Y0 where an operand is expected (R12): a call such as Y1(2). In the text of a
    // function, Y1 alone is Y1(x), as on a TI-84. In a line to calculate it is an error (a TI-84
    // takes the x stored last, which the line does not show), and so is a function that is
    // not defined.
    Result<NodePtr> parse_function_call() {
        const Token token = advance();
        const char digit = input_[token.span.begin + 1];
        const std::string name = function_name(digit);
        const std::string example = std::format("{}(2)", name);
        const bool called = peek().kind == TokenKind::LParen;
        if (in_function() && !called) {
            return make_function_call(digit, make_argument(token.span), token.span);
        }
        if (!in_function()) {
            const auto found = functions_->find(digit);
            if (found == functions_->end()) {
                return fail(ErrorKind::Syntax, undefined_function_message(digit), token.span);
            }
            if (!called) {
                return fail(ErrorKind::Syntax,
                            std::format("{} is a function: write {} for its value at x = 2",
                                        definition_text(digit, found->second), example),
                            token.span);
            }
        }
        Result<ParsedCall> call = parse_call(token, Callee{name, 1, example});
        if (!call) return std::unexpected(call.error());
        return make_function_call(digit, std::move(call->arguments.front()), call->span);
    }

    // The arguments of a call, and the part of the input that the whole call takes, from its
    // name to its ')'.
    struct ParsedCall {
        std::vector<NodePtr> arguments;
        Span span;
    };

    // The rest of a function call (S6) after its name, when a '(' comes next: the arguments
    // separated by commas, and ')'. Their number must be the one the function takes.
    Result<ParsedCall> parse_call(const Token& name, const Callee& function) {
        const Token open = advance();
        // The parentheses of a call are a level of nesting, like any others.
        if (Result<void> entered = enter_nesting(open); !entered) {
            return std::unexpected(entered.error());
        }
        Result<std::vector<NodePtr>> arguments = parse_arguments();
        leave_nesting();
        if (!arguments) return std::unexpected(arguments.error());
        if (peek().kind == TokenKind::End) {  // S4: point at the unclosed '('
            return fail(ErrorKind::Syntax, "Missing ')' to close this '('", open.span);
        }
        if (peek().kind != TokenKind::RParen) return unexpected_after_operand();
        const Token close = advance();

        if (arguments->size() < function.arguments) {  // point where the next one would go
            return fail(ErrorKind::Syntax,
                        std::format("Missing an argument: {} takes {}, as in {}", function.name,
                                    function.arguments, function.example),
                        close.span);
        }
        if (arguments->size() > function.arguments) {  // point at the ones that are too many
            const Span extra{(*arguments)[function.arguments]->span.begin,
                             arguments->back()->span.end};
            return fail(ErrorKind::Syntax,
                        std::format("Too many arguments: {} takes {}, as in {}", function.name,
                                    function.arguments, function.example),
                        extra);
        }
        return ParsedCall{std::move(*arguments), Span{name.span.begin, close.span.end}};
    }

    // The arguments between the parentheses of a call: none, when ')' comes next, or
    // expressions separated by commas.
    Result<std::vector<NodePtr>> parse_arguments() {
        std::vector<NodePtr> arguments;
        if (peek().kind == TokenKind::RParen) return arguments;
        while (true) {
            Result<NodePtr> argument = parse_expression(0);
            if (!argument) return std::unexpected(argument.error());
            arguments.push_back(std::move(*argument));
            if (peek().kind != TokenKind::Comma) return arguments;
            advance();
        }
    }

    // The rest of a line after its expression (S8): "->", then one variable. Only >Frac can
    // come after the variable (step 11). Returns the variable's letter. The messages write
    // the arrow as it was typed: -> or the symbol → (step 13).
    Result<char> parse_store_target() {
        const std::string_view arrow = text_of(advance());
        const Token name = peek();
        if (name.kind == TokenKind::End) {
            return fail(ErrorKind::Syntax,
                        std::format("Missing a variable after '{}', as in 5{}A", arrow, arrow),
                        name.span);
        }
        if (name.kind == TokenKind::Function) {  // R12, such as x^2->Y1
            const std::string function = function_name(input_[name.span.begin + 1]);
            return fail(ErrorKind::Syntax,
                        std::format("Cannot store into {}: it is a function (define it with =, as "
                                    "in {}=x^2)",
                                    function, function),
                        name.span);
        }
        if (name.kind != TokenKind::Name) {
            return fail(
                ErrorKind::Syntax,
                std::format("Only a variable can come after '{}', as in 5{}A", arrow, arrow),
                name.span);
        }
        advance();
        const std::string_view letter = text_of(name);
        if (const BuiltinInfo* builtin = find_builtin(letter)) {  // R8: 3->pi, 3->Ans
            return fail(ErrorKind::Syntax, cannot_store_into(*builtin), name.span);
        }
        // Such as "->AB", "->A+1" or "->A->B"
        if (peek().kind != TokenKind::End && peek().kind != TokenKind::ToFraction) {
            return fail(ErrorKind::Syntax,
                        std::format("Nothing can come after '{}{}' except {}: a variable is one "
                                    "letter",
                                    arrow, letter, kToFraction),
                        rest_of_line());
        }
        // A name that is not built in is a single letter (R6), so it can be a variable.
        return letter.front();
    }

    // Called when a complete operand is followed by something that cannot come next. Returns
    // the error, which converts to a Result of any type.
    std::unexpected<Error> unexpected_after_operand() const {
        const Token& token = peek();
        if (token.kind == TokenKind::RParen) {  // S4
            return fail(ErrorKind::Syntax, "Unmatched ')'", token.span);
        }
        if (token.kind == TokenKind::Comma) {  // S6
            return fail(ErrorKind::Syntax,
                        "A ',' only separates the arguments of a function, as in root(8, 3)",
                        token.span);
        }
        // The messages write -> and >Frac as they were typed, maybe as → and ►Frac (step 13).
        if (token.kind == TokenKind::Store) {  // S8, such as "(1->A)" or "sqrt(4->A)"
            return fail(ErrorKind::Syntax,
                        std::format("'{}' can only come at the end of the line, as in (1+2)*3{}A",
                                    text_of(token), text_of(token)),
                        token.span);
        }
        if (token.kind == TokenKind::ToFraction) {  // step 11, such as "(0.75>Frac)"
            return fail(ErrorKind::Syntax,
                        std::format("'{}' can only come at the end of the line, as in 1/4+1/2{}",
                                    text_of(token), text_of(token)),
                        token.span);
        }
        // What is left is a number right after a number or a name, such as "1 2" or "A2": a *
        // can be left out only before a name or '(', or after ')' (R9, S3). A name or '(' never
        // gets here: parse_expression() takes it as a left-out *.
        return fail(
            ErrorKind::Syntax,
            std::format("Missing an operator before '{}' (write * to multiply)", text_of(token)),
            token.span);
    }

    // R7: tokens_[index] is a name that is neither built in nor a variable with a value. The
    // error marks it together with the unknown single letters right after it, such as the
    // whole of "junk" (j, u, n and k by R6). If these letters are a built-in name except for
    // upper and lower case, the message suggests that name: pi for "PI". Otherwise, if the
    // unknown name is one letter and the same letter in the other case has a value, it suggests
    // that variable: A for "a".
    std::unexpected<Error> unknown_name(std::size_t index) const {
        if (const auto right = name_in_other_case(index)) {
            return did_you_mean(right->letters, right->name);
        }
        const Span unknown = unknown_letters(index);
        const std::string_view letters = text_of(unknown);
        return fail(ErrorKind::Syntax,
                    letters.size() == 1 ? unknown_variable_message(letters.front(), *variables_)
                                        : unknown_name_message(letters),
                    unknown);
    }

    // The letters of tokens_[index], an unknown name, and of the unknown names right after it.
    Span unknown_letters(std::size_t index) const {
        std::size_t last = index;
        while (same_run(last) && !is_known(tokens_[last + 1])) ++last;
        return Span{tokens_[index].span.begin, tokens_[last].span.end};
    }

    // Letters that would be a built-in name if upper and lower case were not told apart.
    struct NameInOtherCase {
        Span letters;
        std::string_view name;  // the built-in name, such as "pi" for the letters PI
    };

    // Looks for such letters around tokens_[index], an unknown name: first the whole run of
    // letters that it is in, then only the unknown ones from it on. In the text of a function,
    // one letter does not count: E is a variable there, with a value or not, and not a wrong e.
    std::optional<NameInOtherCase> name_in_other_case(std::size_t index) const {
        std::size_t first = index;  // the run of letters is tokens_[first] to tokens_[last]
        while (first > 0 && same_run(first - 1)) --first;
        std::size_t last = index;
        while (same_run(last)) ++last;
        const Span run{tokens_[first].span.begin, tokens_[last].span.end};
        for (const Span letters : {run, unknown_letters(index)}) {
            if (in_function() && text_of(letters).size() == 1) continue;
            if (const BuiltinInfo* match = find_builtin_ignoring_case(text_of(letters))) {
                return NameInOtherCase{letters, match->name};
            }
        }
        return std::nullopt;
    }

    std::unexpected<Error> did_you_mean(Span letters, std::string_view suggestion) const {
        return fail(ErrorKind::Syntax, unknown_name_message(text_of(letters), suggestion), letters);
    }

    // Whether a name token is the x of a function (S11): x or X, in the text of a function.
    bool is_argument(const Token& name) const {
        return in_function() && (text_of(name) == "x" || text_of(name) == "X");
    }

    // Whether a name token means something by itself: a built-in name, or a variable with a
    // value; in the text of a function, a built-in name or x.
    bool is_known(const Token& name) const {
        if (find_builtin(text_of(name)) != nullptr) return true;
        if (in_function()) return is_argument(name);
        return variables_->contains(text_of(name).front());  // R6: not built in, so one letter
    }

    // Whether tokens_[i] and tokens_[i + 1] are names with nothing between them: the lexer cut
    // them from one run of letters (R6), like pi and e from "pie".
    bool same_run(std::size_t i) const {
        if (i + 1 >= tokens_.size()) return false;
        const Token& a = tokens_[i];
        const Token& b = tokens_[i + 1];
        return a.kind == TokenKind::Name && b.kind == TokenKind::Name && a.span.end == b.span.begin;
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
    const Variables* variables_ = nullptr;  // the ones that have a value
    const Functions* functions_ = nullptr;  // the ones that are defined
    // Both are nullptr while the text of a function is read (in_function()).
    std::size_t next_ = 0;  // index of the next token to read
    std::size_t depth_ = 0;
    std::size_t operator_count_ = 0;
};

}  // namespace

Result<Statement> parse(std::string_view input, const Variables& variables,
                        const Functions& functions) {
    Result<std::vector<Token>> tokens = tokenize(input);
    if (!tokens) return std::unexpected(tokens.error());
    Parser parser(input, std::move(*tokens), variables, functions);
    return parser.parse_statement();
}

Result<NodePtr> parse_function_text(std::string_view text) {
    Result<std::vector<Token>> tokens = tokenize(text);
    if (!tokens) return std::unexpected(tokens.error());
    Parser parser(text, std::move(*tokens));
    return parser.parse_function_text();
}

Result<void> check_length(std::string_view text) {
    if (text.size() <= kMaxInputLength) return {};
    return fail(ErrorKind::Limit,
                std::format("Input is too long: {} characters (the limit is {})", text.size(),
                            kMaxInputLength),
                Span{kMaxInputLength, text.size()});
}

}  // namespace calc::expr
