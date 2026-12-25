#include "calc/sheet/reader.hpp"

#include <algorithm>
#include <cstddef>
#include <format>
#include <optional>
#include <utility>

#include "calc/expr/limits.hpp"
#include "calc/sheet/derivative.hpp"
#include "names.hpp"
#include "symbols.hpp"

namespace calc::sheet {
namespace {

using Reading = std::expected<ExpressionPtr, Problem>;

std::unexpected<Problem> wrong(std::string message) {
    return std::unexpected(Problem{std::move(message)});
}

std::unexpected<Problem> unfinished() { return std::unexpected(Problem{{}, true}); }

ExpressionPtr make(Kind kind, std::vector<ExpressionPtr> parts) {
    return std::make_shared<const Expression>(Expression{.kind = kind, .parts = std::move(parts)});
}

ExpressionPtr make_name(Kind kind, std::string name) {
    return std::make_shared<const Expression>(Expression{.kind = kind, .name = std::move(name)});
}

ExpressionPtr make_builtin(const expr::BuiltinInfo& builtin, std::vector<ExpressionPtr> parts) {
    return std::make_shared<const Expression>(
        Expression{.kind = Kind::Builtin, .builtin = &builtin, .parts = std::move(parts)});
}

// ---- Expressions ----

// How tightly an operator holds its left and its right side: the same numbers as in the terminal
// program (calc/expr/parser.cpp). With left < right, 1-2-3 is (1-2)-3; with left > right, 2^3^2
// is 2^(3^2).
struct Power {
    int left;
    int right;
};
constexpr Power kSum{10, 11};
constexpr Power kProduct{20, 21};  // also where the sign is left out: 2x
constexpr int kUnaryMinus = 30;    // -2^2 is -(2^2), and -2x is (-2)x
constexpr Power kExponent{40, 39};

struct Operator {
    Kind kind;
    Power power;
};

std::optional<Operator> operator_of(TokenKind kind) {
    switch (kind) {
        case TokenKind::Plus:
            return Operator{Kind::Add, kSum};
        case TokenKind::Minus:
            return Operator{Kind::Subtract, kSum};
        case TokenKind::Times:
            return Operator{Kind::Multiply, kProduct};
        case TokenKind::Divide:
            return Operator{Kind::Divide, kProduct};
        case TokenKind::Caret:
            return Operator{Kind::Power, kExponent};
        default:
            return std::nullopt;
    }
}

// asin for sin, so that sin^-1(x) is asin(x).
const expr::BuiltinInfo* inverse_of(expr::Builtin id) {
    switch (id) {
        case expr::Builtin::Sin:
            return expr::find_builtin("asin");
        case expr::Builtin::Cos:
            return expr::find_builtin("acos");
        case expr::Builtin::Tan:
            return expr::find_builtin("atan");
        default:
            return nullptr;
    }
}

bool is_minus_one(const Expression& expression) {
    return expression.kind == Kind::Negate && expression.parts[0]->kind == Kind::Number &&
           expression.parts[0]->value == 1;
}

// Whether the expression has a Parameter, or a Variable with this name.
bool has_name(const Expression& e, Kind kind, std::string_view name) {
    if (e.kind == kind && e.name == name) return true;
    return std::ranges::any_of(
        e.parts, [&](const ExpressionPtr& part) { return has_name(*part, kind, name); });
}

bool has_parameter(const Expression& e) {
    if (e.kind == Kind::Parameter) return true;
    return std::ranges::any_of(e.parts,
                               [](const ExpressionPtr& part) { return has_parameter(*part); });
}

// The names of the Variables in the expression that no line defines, each once.
void add_undefined(const Expression& e, const Names& names, std::vector<std::string>& found) {
    if (e.kind == Kind::Variable && !names.variables.contains(e.name) &&
        !std::ranges::contains(found, e.name)) {
        found.push_back(e.name);
    }
    for (const ExpressionPtr& part : e.parts) add_undefined(*part, names, found);
}

// The expression, with `other` in the place of the Variable or the Parameter `name`.
ExpressionPtr with_name_as(const ExpressionPtr& e, Kind kind, std::string_view name,
                           const ExpressionPtr& other) {
    if (e->kind == kind && e->name == name) return other;
    if (!has_name(*e, kind, name)) return e;
    Expression copy = *e;
    for (ExpressionPtr& part : copy.parts) part = with_name_as(part, kind, name, other);
    return std::make_shared<const Expression>(std::move(copy));
}

class Parser {
  public:
    Parser(std::vector<Symbol> symbols, const Names& names, std::string_view parameter)
        : symbols_(std::move(symbols)), names_(&names), parameter_(parameter) {}

    // All of the tokens, as one expression.
    Reading read() {
        Reading expression = read_expression(0);
        if (expression && peek().kind != TokenKind::End) return unexpected_after_operand();
        return expression;
    }

  private:
    using Parts = std::expected<std::vector<ExpressionPtr>, Problem>;

    const Symbol& next() const { return symbols_[next_]; }
    const Token& peek() const { return next().token; }
    const Symbol& advance() {  // never past End
        const Symbol& symbol = symbols_[next_];
        if (symbol.token.kind != TokenKind::End) ++next_;
        return symbol;
    }

    // An expression whose operators hold at least as tightly as `least`.
    Reading read_expression(int least) {
        Reading left = read_operand();
        while (left) {
            const bool together = starts_factor();  // 2x: the * is left out
            const std::optional<Operator> op =
                together ? Operator{Kind::Multiply, kProduct} : operator_of(peek().kind);
            if (!op || op->power.left < least) break;
            if (peek().kind == TokenKind::Times && symbols_[next_ + 1].is_differential()) break;
            const std::size_t end = next().end;
            if (!together) advance();
            if (too_many_operators()) return too_complicated();
            Reading right = op->kind == Kind::Divide || op->kind == Kind::Power
                                ? read_together(end)
                                : read_expression(op->power.right);
            if (!right) return right;
            left = make(op->kind, {*left, *right});
        }
        return left;
    }

    // What a / or a ^ takes, or a root or a function without parentheses: one factor, and those
    // that belong to it as well, up to the symbol `end` (symbols.hpp).
    Reading read_together(std::size_t end) {
        const bool minus = peek().kind == TokenKind::Minus;
        if (minus) {
            advance();
            if (too_many_operators()) return too_complicated();
        }
        Reading product = read_expression(kExponent.right);
        while (product && next_ < end) {
            if (too_many_operators()) return too_complicated();
            const Reading factor = read_expression(kExponent.right);
            if (!factor) return factor;
            product = make(Kind::Multiply, {*product, *factor});
        }
        if (!product || !minus) return product;
        return make(Kind::Negate, {*product});
    }

    // Whether the next token starts something that multiplies what was just read. A number does
    // so only after a ): (1+2)3 is fine, but x 2 can also be a ^ that was forgotten.
    bool starts_factor() const {
        switch (peek().kind) {
            case TokenKind::Word:
                return !next().is_differential();
            case TokenKind::Open:
            case TokenKind::Root:
            case TokenKind::Integral:
                return true;
            case TokenKind::Number:
                return next_ > 0 && symbols_[next_ - 1].token.kind == TokenKind::Close;
            case TokenKind::Bar:  // it closes the | before it, if that is still open
                return open_.empty() || open_.back() != TokenKind::Bar;
            default:
                return false;
        }
    }

    Reading read_operand() {
        if (depth_ == 2 * expr::kMaxNestingDepth) return too_complicated();
        ++depth_;
        Reading operand = read_any_operand();
        while (operand) {
            if (peek().kind == TokenKind::Degree) {
                advance();
                operand = degrees(*operand);
            } else if (peek().kind == TokenKind::Prime && is_after_closing()) {
                operand = read_derivative(*operand);
            } else {
                break;
            }
        }
        --depth_;
        return operand;
    }

    // Whether the last symbol was the ) of (x+1) or sin(x), or the second | of |x|.
    bool is_after_closing() const {
        const TokenKind last = symbols_[next_ - 1].token.kind;
        return last == TokenKind::Close || last == TokenKind::Bar;
    }

    // (x^2)' and sin(x)'': the derivative of `operand` by the x of the line.
    Reading read_derivative(const ExpressionPtr& operand) {
        const std::expected<std::string, Problem> primes = read_primes("");
        if (!primes) return std::unexpected(primes.error());
        if (peek().kind == TokenKind::Open) {
            return wrong(
                "For the derivative at 3, write f(x) = x^2, then f'(3). To multiply, write a *");
        }
        std::vector<std::string> undefined;
        add_undefined(*operand, *names_, undefined);
        if (!in_integral_ && !has_parameter(*operand) && undefined.size() == 1) {
            const std::string name = shown_name(undefined[0]);
            return wrong(
                std::format("This derivative is by {}. For one by {}, write f({}) = …, "
                            "then f'({})",
                            parameter_, name, name, name));
        }
        return std::make_shared<const Expression>(
            Expression{.kind = Kind::Derivative, .name = *primes, .parts = {operand}});
    }

    // 30° is 30 in degrees and 30·π/180 in radians, so that sin(30°) is 1/2 in both.
    Reading degrees(const ExpressionPtr& angle) {
        if (names_->angle_mode == expr::AngleMode::Degrees) return angle;
        if (too_many_operators() || too_many_operators()) return too_complicated();
        return degrees_in_radians(angle);
    }

    Reading read_any_operand() {
        switch (peek().kind) {
            case TokenKind::Number: {
                const Token& number = advance().token;
                return std::make_shared<const Expression>(
                    Expression{.value = number.value, .name = number.text});
            }
            case TokenKind::Word:
                return next().is_differential() ? missing_operand() : read_name();
            case TokenKind::Plus:  // +2 is 2
                advance();
                return read_expression(kUnaryMinus);
            case TokenKind::Minus: {
                advance();
                if (too_many_operators()) return too_complicated();
                const Reading operand = read_expression(kUnaryMinus);
                if (!operand) return operand;
                return make(Kind::Negate, {*operand});
            }
            case TokenKind::Root: {  // √(x+1) and √2x
                const Symbol& root = advance();
                const Reading operand =
                    peek().kind == TokenKind::Open ? read_parentheses() : read_together(root.end);
                if (!operand) return operand;
                return make_builtin(*expr::find_builtin(root.token.text), {*operand});
            }
            case TokenKind::Open:
                return read_parentheses();
            case TokenKind::Bar: {  // |x|
                Parts inside = read_inside(TokenKind::Bar);
                if (!inside) return std::unexpected(inside.error());
                return make_builtin(*expr::find_builtin("abs"), std::move(*inside));
            }
            case TokenKind::Integral:
                advance();
                return read_integral();
            case TokenKind::End:
                return unfinished();
            case TokenKind::Equals:
                return wrong("A line can have only one =");
            case TokenKind::Degree:
                return wrong("A ° goes after a number, as in sin(30°)");
            case TokenKind::Prime:
                return misplaced_prime();
            default:
                return missing_operand();
        }
    }

    // There is nothing where a number or a name has to be. That is not wrong, only not finished.
    // The app draws an empty box in 1/(), 2^() and root(,3), so nothing has to be said there.
    std::unexpected<Problem> missing_operand() const {
        const TokenKind before = next_ > 0 ? symbols_[next_ - 1].token.kind : TokenKind::End;
        if (peek().kind == TokenKind::Close || peek().kind == TokenKind::Comma) {
            // Not "before )": the app does not show the ) of 1/(x+).
            switch (before) {
                case TokenKind::Plus:
                    return std::unexpected(Problem{"Something is missing after +", true});
                case TokenKind::Minus:
                    return std::unexpected(Problem{"Something is missing after −", true});
                case TokenKind::Times:
                    return std::unexpected(Problem{"Something is missing after ·", true});
                default:
                    return unfinished();
            }
        }
        return std::unexpected(Problem{"Something is missing between two signs", true});
    }

    // (x+1)
    Reading read_parentheses() {
        const Parts inside = read_inside(TokenKind::Close);
        if (!inside) return std::unexpected(inside.error());
        if (inside->size() != 1) return misplaced_comma();
        return inside->front();
    }

    // What is between ( and ), or between | and |: one expression, or several with commas. The
    // end of the line closes everything that is still open.
    Parts read_inside(TokenKind closing) {
        open_.push_back(advance().token.kind);
        std::vector<ExpressionPtr> inside;
        while (true) {
            const Reading expression = read_expression(0);
            if (!expression) return std::unexpected(expression.error());
            inside.push_back(*expression);
            if (closing != TokenKind::Close || peek().kind != TokenKind::Comma) break;
            advance();
        }
        if (peek().kind != closing && peek().kind != TokenKind::End) {
            return unexpected_after_operand();
        }
        advance();
        open_.pop_back();
        return inside;
    }

    Reading read_name() {
        const Symbol& name = advance();
        switch (name.meaning) {
            case Meaning::Variable:
                break;
            case Meaning::Parameter:
                return make_name(Kind::Parameter, name.token.text);
            case Meaning::Constant:
                return std::make_shared<const Expression>(Expression{
                    .kind = Kind::Constant, .value = name.builtin->value, .builtin = name.builtin});
            case Meaning::Ans:
                return make(Kind::Ans, {});
            case Meaning::Builtin:
                return read_builtin(name);
            case Meaning::Function:
                return name.token.text == "y" ? read_y() : read_call(name.token.text);
            case Meaning::Integral:
                return read_integral();
            case Meaning::Differential:  // not reached
                break;
            case Meaning::Unknown:
                if (std::optional<std::string> advice = other_calculator(name.token.text)) {
                    return wrong(std::move(*advice));
                }
                if (peek().kind == TokenKind::Open || peek().kind == TokenKind::Prime) {
                    return read_unknown_call(name.token.text);
                }
                break;
        }
        return make_name(Kind::Variable, name.token.text);
    }

    // f(2), where the sheet defines f, and its derivatives f'(2), f''(2) and so on.
    Reading read_call(const std::string& name) {
        const std::expected<std::string, Problem> called = read_primes(name);
        if (!called) return std::unexpected(called.error());
        if (peek().kind == TokenKind::End) return unfinished();
        if (peek().kind != TokenKind::Open) {
            return wrong(std::format("{} is a function: write {}(2)", *called, *called));
        }
        const Reading argument = read_value(*called);
        if (!argument) return argument;
        return make_call(*called, {*argument});
    }

    // The ( … ) behind `called`, a function of one value.
    Reading read_value(const std::string& called) {
        const Parts values = read_inside(TokenKind::Close);
        if (!values) return std::unexpected(values.error());
        if (values->size() != 1) {
            return wrong(std::format("{} takes one value, as in {}(2)", called, called));
        }
        if (peek().kind == TokenKind::Prime) {  // f(2)' is not f'(2)
            return wrong(std::format("Write the ' before the (, as in {}'(2)", called));
        }
        return values->front();
    }

    // y', y'' and y(2), where a line such as y = x^2 says what y is. A y' without a ( is at the x
    // of the line, as in a textbook.
    Reading read_y() {
        const std::expected<std::string, Problem> primes = read_primes("");
        if (!primes) return std::unexpected(primes.error());
        const std::string name = std::string(kCurveOfY) + *primes;
        if (peek().kind != TokenKind::Open) {
            return make_call(name, {read_as(in_integral_ ? "x" : std::string(parameter_))});
        }
        const Reading argument = read_value("y" + *primes);
        if (!argument) return argument;
        // y(x + 1) can also be y times x + 1.
        const bool unclear = primes->empty() && (has_parameter(**argument) ||
                                                 has_name(**argument, Kind::Variable, "y"));
        return make_call(unclear ? "y" : name, {*argument});
    }

    // A name that no line defines, as it is read: in an equation about a, x is no Parameter.
    ExpressionPtr read_as(const std::string& name) const {
        return make_name(name == parameter_ ? Kind::Parameter : Kind::Variable, name);
    }

    // g(2) or g'(2), where nothing defines g. The line is read to its end all the same.
    Reading read_unknown_call(const std::string& name) {
        const std::expected<std::string, Problem> called = read_primes(name);
        if (!called) return std::unexpected(called.error());
        if (name == "y" && *called != name) {
            return std::unexpected(Problem{
                std::format("For {}, another line has to say what y is, as in y = x^2", *called),
                true});
        }
        if (peek().kind == TokenKind::End) return unfinished();
        if (peek().kind != TokenKind::Open) {  // g' + 1
            return wrong(std::format("{} is a function: write {}(2)", *called, *called));
        }
        Parts arguments = read_inside(TokenKind::Close);
        if (!arguments) return std::unexpected(arguments.error());
        return make_call(*called, std::move(*arguments));
    }

    // The name of a function with the ' after it: f''.
    std::expected<std::string, Problem> read_primes(const std::string& name) {
        std::string called = name;
        while (peek().kind == TokenKind::Prime) {
            advance();
            called += '\'';
        }
        if (called.size() - name.size() > kMaxDerivativeOrder) {
            return wrong(
                std::format("A function can have at most {} ', as in f''(x)", kMaxDerivativeOrder));
        }
        return called;
    }

    static ExpressionPtr make_call(const std::string& name, std::vector<ExpressionPtr> arguments) {
        return std::make_shared<const Expression>(
            Expression{.kind = Kind::Call, .name = name, .parts = std::move(arguments)});
    }

    // sqrt(2), root(8, 3), sin x, sin^2 x or sin^-1 x.
    Reading read_builtin(const Symbol& name) {
        const expr::BuiltinInfo& function = *name.builtin;
        if (peek().kind == TokenKind::Prime) {  // sin'(x)
            return wrong(std::format("For the derivative, write {}(x)'", function.name));
        }
        ExpressionPtr exponent;
        if (peek().kind == TokenKind::Caret && function.arguments == 1) {
            advance();
            const Reading read = read_exponent_of_name();
            if (!read) return read;
            exponent = *read;
        }
        std::vector<ExpressionPtr> arguments;
        if (peek().kind == TokenKind::Open) {
            Parts inside = read_inside(TokenKind::Close);
            if (!inside) return std::unexpected(inside.error());
            arguments = std::move(*inside);
        } else if (peek().kind == TokenKind::End) {
            return unfinished();
        } else if (function.arguments == 1 && starts_bare_argument()) {
            const Reading argument = read_together(name.end);
            if (!argument) return argument;
            arguments.push_back(*argument);
        }
        if (arguments.size() != function.arguments) {
            return wrong(std::format("{} takes {} value{}, as in {}", function.name,
                                     function.arguments, function.arguments == 1 ? "" : "s",
                                     function.example));
        }
        if (exponent && is_minus_one(*exponent)) {
            if (const expr::BuiltinInfo* inverse = inverse_of(function.id)) {
                return make_builtin(*inverse, std::move(arguments));
            }
        }
        const ExpressionPtr call = make_builtin(function, std::move(arguments));
        return exponent ? make(Kind::Power, {call, exponent}) : call;
    }

    bool starts_bare_argument() const {
        return peek().kind == TokenKind::Number || peek().kind == TokenKind::Minus ||
               starts_factor();
    }

    // The 2 of sin^2 x: a number, a name or something in parentheses, and no more than that.
    Reading read_exponent_of_name() {
        if (peek().kind != TokenKind::Minus) return read_operand();
        advance();
        const Reading operand = read_operand();
        if (!operand) return operand;
        return make(Kind::Negate, {*operand});
    }

    // ---- Integrals (step 20) ----

    // ∫(x^2, 0, 1), after the ∫ or int. Also ∫(x^2 dx, 0, 1), with the d of what it is over, and
    // ∫(x^2, x, 0, 1), as fnInt on a TI-84. Without dx, it is over x; or if there is no x in it,
    // over the one name that no line defines: ∫(4.9t^2, 0, 2) is over t.
    Reading read_integral() {
        static constexpr std::string_view kExample = "∫(x^2, 0, 1)";
        if (peek().kind == TokenKind::End) return unfinished();
        if (peek().kind != TokenKind::Open) {
            return wrong(std::format("Write an integral as {}", kExample));
        }
        if (in_integral_) return wrong("An integral inside an integral cannot be calculated yet");
        in_integral_ = true;
        open_.push_back(advance().token.kind);
        std::vector<ExpressionPtr> parts;
        std::optional<std::string> written;  // the x of dx
        if (next().is_differential()) {      // ∫(dx, 0, 1) is ∫(1 dx, 0, 1)
            parts.push_back(
                std::make_shared<const Expression>(Expression{.value = 1, .name = "1"}));
        }
        while (true) {
            if (parts.empty() || !next().is_differential()) {
                const Reading part = read_expression(0);
                if (!part) {
                    in_integral_ = false;
                    return part;
                }
                parts.push_back(*part);
            }
            if (parts.size() == 1) written = read_differential();
            if (peek().kind != TokenKind::Comma) break;
            advance();
        }
        in_integral_ = false;
        const bool closed = peek().kind == TokenKind::Close;
        if (!closed && peek().kind != TokenKind::End) return unexpected_after_operand();
        advance();
        open_.pop_back();
        if (parts.size() < 3) {
            if (!closed) return unfinished();
            return wrong(std::format("An integral needs its two ends, as in {}", kExample));
        }
        if (const std::optional<std::string> after = read_differential()) {
            if (written && *written != *after) {
                return wrong(
                    std::format("This integral cannot be over both {} and {}", *written, *after));
            }
            written = after;
        }
        const bool four = parts.size() == 4;  // ∫(x^2, x, 0, 1)
        if (parts.size() > 4 ||
            (four && parts[1]->kind != Kind::Variable && parts[1]->kind != Kind::Parameter)) {
            return wrong(std::format("An integral has three parts, as in {}", kExample));
        }
        std::optional<std::string> variable = written;
        if (four) {
            if (written && *written != parts[1]->name) {
                return wrong(std::format("This integral cannot be over both {} and {}", *written,
                                         parts[1]->name));
            }
            variable = parts[1]->name;
        }
        ExpressionPtr integrand = parts.front();
        // ∫(y, 0, 1) is ∫ y dx where a line such as y = x^2 says what y is, but not ∫(y dy, 0, 1).
        if (names_->y && variable != "y") {
            integrand = with_name_as(integrand, read_as("y")->kind, "y",
                                     make_call(std::string(kCurveOfY), {read_as("x")}));
        }
        if (!variable) {
            std::vector<std::string> undefined;
            add_undefined(*integrand, *names_, undefined);
            // x also where it is not the parameter: in an equation about a, as in ∫(a x, 0, 1) = 2.
            if (has_name(*integrand, Kind::Parameter, "x") ||
                has_name(*integrand, Kind::Variable, "x")) {
                variable = "x";
            } else if (undefined.size() == 1) {
                variable = undefined.front();
            } else if (undefined.empty()) {
                variable = has_parameter(*integrand) ? std::string(parameter_) : "x";
            } else {
                return wrong(
                    std::format("Write d{} or d{} after what is integrated, to say what "
                                "the integral is over",
                                undefined[0], undefined[1]));
            }
        }
        if (*variable != parameter_) {
            if (has_parameter(*integrand)) {
                return wrong(std::format("{} cannot be used in an integral over {} yet", parameter_,
                                         *variable));
            }
            integrand = with_name_as(integrand, Kind::Variable, *variable,
                                     make_name(Kind::Parameter, *variable));
        }
        const ExpressionPtr& from = parts[parts.size() - 2];
        const ExpressionPtr& to = parts.back();
        if (has_parameter(*from) || has_parameter(*to)) {
            return wrong(std::format("The ends of an integral cannot use {}", parameter_));
        }
        return std::make_shared<const Expression>(
            Expression{.kind = Kind::Integral, .name = *variable, .parts = {integrand, from, to}});
    }

    // dx, or the ·dx of x^2·dx: returns its letter. Nothing if there is none here.
    std::optional<std::string> read_differential() {
        if (peek().kind == TokenKind::Times && symbols_[next_ + 1].is_differential()) advance();
        if (!next().is_differential()) return std::nullopt;
        advance();  // the d
        return advance().token.text;
    }

    // What to say to a name from another calculator, if nothing in the sheet has it. Nothing for
    // other names.
    static std::optional<std::string> other_calculator(std::string_view name) {
        if (name == "fnInt") return "For an integral, write int(x^2, 0, 1)";
        if (name == "nDeriv") return "For a derivative, write f(x) = x^2, then f'(3)";
        if (name == "solve") return "To solve an equation, write it on a line, as in x^2 = 2";
        // log2(8), and sin2(x), which could be sin(2x) or sin²(x)
        const std::size_t first_digit = name.find_first_of("0123456789");
        if (first_digit == std::string_view::npos) return std::nullopt;
        const std::string_view after = name.substr(first_digit);
        const std::string_view digits = after.substr(0, after.find_first_not_of("0123456789"));
        const std::string_view before = name.substr(0, first_digit);
        if (before.ends_with("log")) {
            if (digits == "10") return "The base of log is 10 already: write log(100)";
            return std::format("For a logarithm with base {}, write ln(8)/ln({})", digits, digits);
        }
        const expr::BuiltinInfo* const function = find_known_name(before);
        if (function == nullptr || function->arguments != 1 || digits.size() < after.size()) {
            return std::nullopt;
        }
        return std::format("Write {}({}x) or {}(x)^{}", before, digits, before, digits);
    }

    // What to say when a complete expression is followed by something that cannot come next.
    std::unexpected<Problem> unexpected_after_operand() const {
        switch (peek().kind) {
            case TokenKind::Close:
                return wrong("There is no ( for this )");
            case TokenKind::Comma:
                return misplaced_comma();
            case TokenKind::Number:
                return wrong(std::format("Something is missing before {}", peek().text));
            case TokenKind::Prime:
                return misplaced_prime();
            case TokenKind::Equals:
                return wrong("A line can have only one =");
            case TokenKind::Less:
            case TokenKind::LessEqual:
            case TokenKind::Greater:
            case TokenKind::GreaterEqual:
                return wrong("< and > only give a range after an equation, as in x^2 = 2, x > 0");
            default:
                return wrong("Something is missing here");
        }
    }

    static std::unexpected<Problem> misplaced_prime() {
        return wrong("A ' goes after a function or a ), as in f'(x) and (x^2)'");
    }
    static std::unexpected<Problem> misplaced_comma() {
        return wrong("A comma only separates the values of a function");
    }

    // Counts one more operator. With too many, the tree would be too deep.
    bool too_many_operators() { return ++operators_ > expr::kMaxOperators; }
    static std::unexpected<Problem> too_complicated() {
        return wrong("This line is too complicated");
    }

    std::vector<Symbol> symbols_;
    const Names* names_;
    std::string_view parameter_;
    bool in_integral_ = false;
    std::size_t next_ = 0;         // index of the next symbol to read
    std::vector<TokenKind> open_;  // the ( and | that are not closed yet, the last one at the end
    std::size_t depth_ = 0;        // operands that are inside each other
    std::size_t operators_ = 0;
};

}  // namespace

const expr::BuiltinInfo* find_known_name(std::string_view name, bool any_case) {
    if (name == "π") return expr::find_builtin("pi");
    for (const std::string_view function : {"asin", "acos", "atan"}) {  // arcsin is asin
        if (name.size() == 6 && name.starts_with("arc") && name.substr(3) == function.substr(1)) {
            return expr::find_builtin(function);
        }
    }
    if (const expr::BuiltinInfo* builtin = expr::find_builtin(name)) {
        // √ is not a name here: the tokenizer knows it.
        return builtin->name == name ? builtin : nullptr;
    }
    return any_case && name.size() >= 2 ? expr::find_builtin_ignoring_case(name) : nullptr;
}

std::expected<ExpressionPtr, Problem> read_expression(std::span<const Token> tokens,
                                                      const Names& names,
                                                      std::string_view parameter) {
    return Parser(symbols_of(tokens, names, parameter), names, parameter).read();
}

}  // namespace calc::sheet
