#include "calc/sheet/reader.hpp"

#include <algorithm>
#include <cstddef>
#include <format>
#include <limits>
#include <optional>
#include <utility>

#include "calc/expr/limits.hpp"
#include "calc/sheet/derivative.hpp"
#include "calc/sheet/special.hpp"
#include "names.hpp"
#include "symbols.hpp"

namespace calc::sheet {
namespace {

using Reading = std::expected<ExpressionPtr, Problem>;

std::unexpected<Problem> wrong(std::string message) {
    return std::unexpected(Problem{.message = std::move(message)});
}

// Something is not typed yet.
std::unexpected<Problem> unfinished(std::string message) {
    return std::unexpected(
        Problem{.message = std::move(message), .unfinished = true, .can_wait = true});
}

ExpressionPtr make_name(Kind kind, std::string name) {
    return std::make_shared<const Expression>(Expression{.kind = kind, .name = std::move(name)});
}

bool is_word(const Token& token, std::string_view text) {
    return token.kind == TokenKind::Word && token.text == text;
}

// Functions of textbooks that can be written with the ones there are.
constexpr std::pair<std::string_view, std::string_view> kWrittenAs[] = {
    {"sec", "1/cos(x)"},          {"csc", "1/sin(x)"},
    {"cosec", "1/sin(x)"},        {"cot", "1/tan(x)"},
    {"ctg", "1/tan(x)"},          {"tg", "tan(x)"},
    {"arctg", "atan(x)"},         {"inv", "(x)^-1"},
    {"inverse", "(x)^-1"},        {"ref", "rref(x)"},
    {"cis", "cos(x) + i sin(x)"}, {"IQR", "Q3(x) - Q1(x)"},
    {"iqr", "Q3(x) - Q1(x)"},     {"range", "max(x) - min(x)"},
};

// Whether the `formula` of such a function is a sum or a difference.
bool is_sum(std::string_view formula) {
    return !formula.starts_with('(') && (formula.contains(" + ") || formula.contains(" - "));
}

// Functions of other calculators that this one does not have yet.
constexpr std::string_view kNotYet[] = {
    "floor",  "ceil",     "round", "trunc",       "frac",         "sign",     "sgn",      "mod",
    "gcd",    "lcm",      "sinh",  "cosh",        "tanh",         "lim",      "rand",     "fact",
    "limit",  "trace",    "eig",   "eigenvalues", "eigenvectors", "rank",     "augment",  "factor",
    "expand", "simplify", "sort",  "seq",         "percentile",   "quantile", "quartile",
};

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
constexpr Power kChoose{35, 36};   // 2·10 nCr 3 is 2·(10 nCr 3)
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

// Whether the value can be a list, as far as that can be told without the values of the names.
bool can_be_list(const Expression& e) {
    switch (e.kind) {
        case Kind::List:
        case Kind::Variable:
        case Kind::Ans:
        case Kind::Parameter:  // the first column of a table
            return true;
        case Kind::Index:  // L[2, 3], and the row A[1] of a matrix
            return e.parts[1]->kind == Kind::List || can_be_list(*e.parts[0]);
        case Kind::Derivative:
        case Kind::Integral:
            return false;
        case Kind::Special:
            if (e.special->id == SpecialId::Mode || e.special->id == SpecialId::Identity) {
                return true;
            }
            if (takes_list(e.special->id) && e.parts.size() == 1) return false;  // max(L)
            break;
        default:
            break;
    }
    return std::ranges::any_of(e.parts,
                               [](const ExpressionPtr& part) { return can_be_list(*part); });
}

class Parser {
  public:
    Parser(std::span<const Token> tokens, const Names& names, std::string_view parameter)
        : tokens_(tokens),
          symbols_(symbols_of(tokens, names, parameter)),
          names_(&names),
          parameter_(parameter) {}

    // All of the tokens, as one expression.
    Reading read() {
        Reading expression = read_expression(0);
        if (!expression || peek().kind == TokenKind::End) return expression;
        if (peek().kind == TokenKind::Comma) return list_without_brackets(*expression);
        return unexpected_after_operand();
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

    // ---- Places ----

    // An expression that was read from the symbol `first` up to the next one.
    ExpressionPtr make(Expression expression, std::size_t first) const {
        // A line has at most 1000 bytes.
        expression.from = static_cast<std::uint16_t>(symbols_[first].token.from);
        expression.to = static_cast<std::uint16_t>(symbols_[next_ - 1].token.to);
        return std::make_shared<const Expression>(std::move(expression));
    }
    ExpressionPtr make(Kind kind, std::vector<ExpressionPtr> parts, std::size_t first) const {
        return make(Expression{.kind = kind, .parts = std::move(parts)}, first);
    }
    ExpressionPtr make_builtin(const expr::BuiltinInfo& builtin, std::vector<ExpressionPtr> parts,
                               std::size_t first) const {
        return make(
            Expression{.kind = Kind::Builtin, .builtin = &builtin, .parts = std::move(parts)},
            first);
    }

    // The symbols from `first` up to `end` are wrong. `instead` can be written there.
    std::unexpected<Problem> wrong_at(std::size_t first, std::size_t end, std::string message,
                                      std::string instead = {}) const {
        return std::unexpected(Problem{.message = std::move(message),
                                       .from = symbols_[first].token.from,
                                       .to = symbols_[end - 1].token.to,
                                       .instead = std::move(instead)});
    }
    std::unexpected<Problem> wrong_from(std::size_t first, std::string message,
                                        std::string instead = {}) const {
        return wrong_at(first, next_, std::move(message), std::move(instead));
    }
    std::unexpected<Problem> next_is_wrong(std::string message) const {
        return wrong_at(next_, next_ + 1, std::move(message));
    }

    // ---- Expressions ----

    // An expression whose operators hold at least as tightly as `least`.
    Reading read_expression(int least) {
        const std::size_t first = next_;
        Reading left = read_operand();
        while (left) {
            const bool together = starts_factor();  // 2x: the * is left out
            const std::optional<Operator> op = together      ? Operator{Kind::Multiply, kProduct}
                                               : is_choice() ? Operator{Kind::Special, kChoose}
                                                             : operator_of(peek().kind);
            if (!op || op->power.left < least) break;
            if (peek().kind == TokenKind::Times && symbols_[next_ + 1].is_differential()) break;
            const std::size_t end = next().end;
            const SpecialFunction* const special = next().special;
            if (!together) advance();
            if (too_many_operators()) return too_complicated();
            Reading right = op->kind == Kind::Divide  ? read_together(end)
                            : op->kind == Kind::Power ? read_together(end, kExponent.right)
                                                      : read_expression(op->power.right);
            if (!right) return right;
            left = op->kind == Kind::Special ? make_special(*special, {*left, *right}, first)
                                             : make(op->kind, {*left, *right}, first);
        }
        return left;
    }

    // Whether the next symbol is the nCr of 10 nCr 3.
    bool is_choice() const {
        return peek().kind == TokenKind::Word && next().meaning == Meaning::Choice;
    }

    // What a / or a ^ takes, or a root or a function without parentheses: one factor, and those
    // that belong to it as well, up to the symbol `end` (symbols.hpp). A factor can be 10 nCr 3,
    // but not in an exponent.
    Reading read_together(std::size_t end, int least = kChoose.left) {
        const std::size_t first = next_;
        const bool minus = peek().kind == TokenKind::Minus;
        if (minus) {
            advance();
            if (too_many_operators()) return too_complicated();
        }
        const std::size_t first_factor = next_;
        Reading product = read_expression(least);
        while (product && next_ < end) {
            if (too_many_operators()) return too_complicated();
            const Reading factor = read_expression(least);
            if (!factor) return factor;
            product = make(Kind::Multiply, {*product, *factor}, first_factor);
        }
        if (!product || !minus) return product;
        return make(Kind::Negate, {*product}, first);
    }

    // Whether the next token starts something that multiplies what was just read. A number does
    // so only after a ) or π: (1+2)3 is fine, but x 2 can also be a ^ that was forgotten.
    bool starts_factor() const {
        switch (peek().kind) {
            case TokenKind::Word:
                return !next().is_differential() && next().meaning != Meaning::Choice;
            case TokenKind::OpenBracket:
                return !next().next_row;
            case TokenKind::Open:
            case TokenKind::Root:
            case TokenKind::Integral:
                return true;
            case TokenKind::Number:
                return next_ > 0 && ends_before_number(symbols_[next_ - 1]);
            case TokenKind::Bar:  // it closes the | before it, if that is still open
                if (in_probability_ && open_.back() == TokenKind::Open) return false;  // P(A | B)
                return open_.empty() || open_.back() != TokenKind::Bar;
            default:
                return false;
        }
    }

    Reading read_operand() {
        if (depth_ == 2 * expr::kMaxNestingDepth) return too_complicated();
        ++depth_;
        const std::size_t first = next_;
        Reading operand = read_any_operand();
        while (operand) {
            if (peek().kind == TokenKind::Degree) {
                advance();
                operand = degrees(*operand, first);
            } else if (peek().kind == TokenKind::Prime && is_after_closing()) {
                operand = read_derivative(*operand, first);
            } else if (peek().kind == TokenKind::Factorial) {
                if (symbols_[next_ - 1].token.kind == TokenKind::Factorial) {  // 3!!
                    operand = wrong_at(next_ - 1, next_ + 1,
                                       "For the factorial of a factorial, write (3!)!");
                    break;
                }
                advance();
                if (too_many_operators()) return too_complicated();
                operand = make_special(special(SpecialId::Factorial), {*operand}, first);
            } else if (can_be_index(symbols_, next_) &&
                       (in_list_function_ || can_be_list(**operand))) {
                operand = read_index(*operand, first);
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
    Reading read_derivative(const ExpressionPtr& operand, std::size_t first) {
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
        return make(Expression{.kind = Kind::Derivative, .name = *primes, .parts = {operand}},
                    first);
    }

    // 30° is 30 in degrees and 30·π/180 in radians, so that sin(30°) is 1/2 in both.
    Reading degrees(const ExpressionPtr& angle, std::size_t first) {
        if (names_->angle_mode == expr::AngleMode::Degrees) return angle;
        if (too_many_operators() || too_many_operators()) return too_complicated();
        return make(*degrees_in_radians(angle), first);
    }

    Reading read_any_operand() {
        const std::size_t first = next_;
        switch (peek().kind) {
            case TokenKind::Number: {
                const Token& number = advance().token;
                return make(Expression{.value = number.value, .name = number.text}, first);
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
                return make(Kind::Negate, {*operand}, first);
            }
            case TokenKind::Root: {  // √(x+1) and √2x
                const Symbol& root = advance();
                const Reading operand =
                    peek().kind == TokenKind::Open ? read_parentheses() : read_together(root.end);
                if (!operand) return operand;
                return make_builtin(*expr::find_builtin(root.token.text), {*operand}, first);
            }
            case TokenKind::Open:
                return read_parentheses();
            case TokenKind::OpenBracket:
                return read_list();
            case TokenKind::Dots:
                return misplaced_dots();
            case TokenKind::Bar: {  // |x|
                Parts inside = read_inside(TokenKind::Bar);
                if (!inside) return std::unexpected(inside.error());
                return make_builtin(*expr::find_builtin("abs"), std::move(*inside), first);
            }
            case TokenKind::Integral:
                advance();
                return read_integral(first);
            case TokenKind::Equals:
                if (next_ == 0 && !peek().text.empty()) {  // x == 2
                    return std::unexpected(Problem{.message = "An equation has one =",
                                                   .from = peek().from - peek().text.size(),
                                                   .to = peek().to,
                                                   .instead = "="});
                }
                return next_is_wrong(std::string(kOnlyOneEquals));
            case TokenKind::Tilde:
                return next_is_wrong(std::string(kOnlyForFits));
            case TokenKind::Degree:
                return next_is_wrong("A ° goes after a number, as in sin(30°)");
            case TokenKind::Factorial:
                return next_is_wrong("A ! goes after a number, as in 5!");
            case TokenKind::Prime:
                return misplaced_prime();
            case TokenKind::Less:
                if (std::optional<Problem> vector = vector_with_points()) {
                    return std::unexpected(std::move(*vector));
                }
                return missing_operand();
            default:
                return missing_operand();
        }
    }

    // There is nothing where a number or a name has to be. That is not wrong, only not finished.
    std::unexpected<Problem> missing_operand() const {
        const TokenKind here = peek().kind;
        if (closes(here) && open_.empty()) return no_open_for_close();
        if (here == TokenKind::Comma && open_.empty()) return misplaced_comma(next_);
        if (here == TokenKind::Semicolon && !is_in_brackets()) return misplaced_semicolon();
        if (is_comparison(here)) return inequality();
        if (here == TokenKind::Times) return unfinished("Something is missing before ·");
        if (here == TokenKind::Caret) return unfinished("Something is missing before the exponent");
        // Not "before )": the app does not show the ) of 1/(x+). In 2*/3 the 2* is above the line.
        switch (next_ > 0 ? symbols_[next_ - 1].token.kind : TokenKind::End) {
            case TokenKind::Plus:
                return unfinished("Something is missing after +");
            case TokenKind::Minus:
                return unfinished("Something is missing after −");
            case TokenKind::Times:
                return unfinished("Something is missing after ·");
            default:  // The app draws a box there: in 1/, (/3), 2^, √ and between ( and )
                return unfinished("Fill in the empty box");
        }
    }

    // (x+1)
    Reading read_parentheses() {
        const std::size_t first = next_;
        const Parts inside = read_inside(TokenKind::Close);
        if (!inside) return std::unexpected(inside.error());
        if (inside->size() == 1) return inside->front();
        // (1,5) is a pair of numbers; (1,000) and (1,5 + 2) have one number with a comma.
        const bool is_pair = inside->size() == 2 && !is_in_thousands(comma_) &&
                             std::ranges::all_of(*inside, is_written_number);
        if (!is_pair && number_with_comma(tokens_, symbols_[comma_].source)) {
            return misplaced_comma(comma_);
        }
        // A line that is only points does not come here (pairs.hpp).
        return wrong_from(first,
                          inside->size() == 2 ? "A point has a line of its own, as in P = (2, 3). "
                                                "A vector is written in [ ]"
                                              : "A list is written in [ ]",
                          in_brackets(*inside));
    }

    static bool is_written_number(const ExpressionPtr& e) {
        return (e->kind == Kind::Negate ? *e->parts[0] : *e).kind == Kind::Number;
    }

    static std::string in_brackets(const std::vector<ExpressionPtr>& items) {
        std::string text = "[";
        for (const ExpressionPtr& item : items) {
            text += (text.size() > 1 ? ", " : "") + input_text(*item);
        }
        return text + "]";
    }

    // <1, 2, 3> is a vector in some textbooks. The < is next. Nothing for another <.
    std::optional<Problem> vector_with_points() {
        const std::size_t first = next_;
        std::vector<ExpressionPtr> items;
        do {
            advance();  // the < or a comma
            const Reading item = read_expression(0);
            if (!item) break;
            items.push_back(*item);
        } while (peek().kind == TokenKind::Comma);
        if (items.size() > 1 && peek().kind == TokenKind::Greater) {
            advance();
            return wrong_from(first, "A vector is written in [ ]", in_brackets(items)).error();
        }
        next_ = first;
        return std::nullopt;
    }

    // What is between ( and ), or between | and |: one expression, or several with commas. The
    // end of the line closes everything that is still open.
    Parts read_inside(TokenKind closing) {
        open_.push_back(advance().token.kind);
        std::vector<ExpressionPtr> inside;
        std::size_t first_comma = 0;
        while (true) {
            const Reading expression = read_expression(0);
            if (!expression) return std::unexpected(expression.error());
            inside.push_back(*expression);
            if (closing != TokenKind::Close || peek().kind != TokenKind::Comma) break;
            if (inside.size() == 1) first_comma = next_;
            advance();
        }
        comma_ = first_comma;
        if (peek().kind != closing && peek().kind != TokenKind::End) {
            return unexpected_after_operand();
        }
        advance();
        open_.pop_back();
        return inside;
    }

    // ---- Lists and matrices (step 23) ----

    // [3, 5, 8], [1, ..., 10] or [1...10]; or the matrix [2, 1; 1, -1], which is a list of its
    // rows, as [[2, 1], [1, -1]] is. The brackets of 2[a + b] are like parentheses.
    Reading read_list() {
        const std::size_t first = next_;
        Parts items = read_items();
        if (!items) return std::unexpected(items.error());
        const TokenKind before = first > 0 ? symbols_[first - 1].token.kind : TokenKind::End;
        const TokenKind behind = peek().kind;
        const auto divides = [](TokenKind kind) {
            return kind == TokenKind::End || kind == TokenKind::Comma ||
                   kind == TokenKind::Semicolon;
        };
        const bool alone = (divides(before) || opens(before)) &&
                           (divides(behind) || closes(behind) || can_be_index(symbols_, next_));
        const bool matrix = items->front()->kind == Kind::List;
        if (items->size() == 1 && (!alone || are_like_parentheses(first)) && !matrix) {
            return items->front();
        }
        return make(Kind::List, std::move(*items), first);
    }

    // Whether the brackets from `first` on, which were just read, are another kind of parentheses,
    // although they stand alone: because they are all that is in ( ), as the app writes it when
    // 1/[x + 1] is typed there, or what is integrated. But f([5]) and mean([5]) get a list.
    bool are_like_parentheses(std::size_t first) const {
        if (first == 0 || symbols_[first - 1].token.kind != TokenKind::Open) return false;
        const TokenKind behind = peek().kind;
        const bool all = behind == TokenKind::Close || behind == TokenKind::End;
        if (first == 1) return all;
        const Symbol& before = symbols_[first - 2];
        if (before.token.kind == TokenKind::Integral || before.meaning == Meaning::Integral) {
            return true;
        }
        if (before.meaning == Meaning::Builtin) return true;  // sqrt([x + 1]), root([x + 1], 3)
        const bool calls =
            before.meaning == Meaning::Function || before.meaning == Meaning::Special ||
            before.meaning == Meaning::Choice || before.meaning == Meaning::Probability ||
            before.meaning == Meaning::Distribution;
        return all && !calls;
    }

    // What is between [ and ], where ... can stand for the numbers between two others. If there is
    // a ; between them, these are the rows, and each is a List. The places in L[2, 3] can be a
    // list, as in L[[2, 3]], but have no rows.
    Parts read_items(bool places = false) {
        open_.push_back(advance().token.kind);
        std::vector<ExpressionPtr> rows;
        std::size_t first_in_row = next_;
        std::vector<ExpressionPtr> items;
        std::size_t since_dots = 0;  // the numbers after those that ... stands for
        while (true) {
            if (peek().kind == TokenKind::Dots) {
                if (since_dots == 0) return misplaced_dots();
                items.push_back(make(Kind::Dots, {}, next_++));
                if (peek().kind == TokenKind::Comma) advance();
                if (peek().kind == TokenKind::Dots) return misplaced_dots();
                if (peek().kind == TokenKind::End) return unfinished(std::string(kLastNumber));
                if (peek().kind == TokenKind::CloseBracket) {
                    return next_is_wrong(std::string(kLastNumber));
                }
                since_dots = 0;
            }
            const bool after_dots = !items.empty() && items.back()->kind == Kind::Dots;
            const std::size_t first = next_;
            const Reading item = read_expression(0);
            if (!item) return std::unexpected(item.error());
            if (places && (*item)->kind == Kind::List &&
                !(items.empty() && peek().kind == TokenKind::CloseBracket)) {
                return wrong_from(first, "A list cannot have another list in it yet");
            }
            items.push_back(*item);
            if (!after_dots) ++since_dots;
            if (peek().kind == TokenKind::Dots || next().next_row) continue;
            if (peek().kind == TokenKind::Semicolon && !places) {
                rows.push_back(row_of(std::move(items), first_in_row));
                advance();
                items.clear();
                first_in_row = next_;
                since_dots = 0;
                continue;
            }
            if (peek().kind != TokenKind::Comma) break;
            if (std::optional<Problem> number = large_number(next().source)) {
                return std::unexpected(std::move(*number));
            }
            if (symbols_[next_ + 1].token.kind == TokenKind::Dots) {
                advance();
                continue;
            }
            advance();
        }
        if (peek().kind != TokenKind::CloseBracket && peek().kind != TokenKind::End) {
            if (peek().kind == TokenKind::Close) return next_is_wrong("A list ends with ]");
            return unexpected_after_operand();
        }
        if (!rows.empty()) {
            rows.push_back(row_of(std::move(items), first_in_row));
            items = std::move(rows);
        }
        advance();
        open_.pop_back();
        return items;
    }

    // The row [2, 1] of [2, 1; 1, -1], up to the next symbol. It can be written as a list too.
    ExpressionPtr row_of(std::vector<ExpressionPtr> items, std::size_t first) const {
        if (items.size() == 1 && items.front()->kind == Kind::List) return items.front();
        return make(Kind::List, std::move(items), first);
    }

    // What to say to [1,000, 2,000], which would be the list of 1, 0, 2 and 0. `comma` is the token
    // of the first one. Nothing for [100,200].
    std::optional<Problem> large_number(std::size_t comma) const {
        std::optional<Problem> number = number_with_comma(tokens_, comma);
        for (std::size_t k = comma + 1; number && tokens_[k].to <= number->to; k += 2) {
            const std::string& digits = tokens_[k].text;
            if (digits.size() >= 3 && digits[0] == '0' && digits[1] != '.') return number;
            if (tokens_[k + 1].kind != TokenKind::Comma) break;
        }
        return std::nullopt;
    }

    // L[2]; or L[2, 3] and L[1...3], which are lists again. The list starts at the symbol `first`.
    Reading read_index(const ExpressionPtr& list, std::size_t first) {
        const std::size_t open = next_;
        Parts places = read_items(true);
        if (!places) return std::unexpected(places.error());
        if (too_many_operators()) return too_complicated();
        const ExpressionPtr place =
            places->size() == 1 ? places->front() : make(Kind::List, std::move(*places), open);
        return make(Kind::Index, {list, place}, first);
    }

    // 3, 5, 8 is most likely a list. Its first number was just read.
    std::unexpected<Problem> list_without_brackets(const ExpressionPtr& first_item) {
        const std::size_t comma = next_;
        std::string text = "[" + input_text(*first_item);
        bool is_list = !has_parameter(*first_item) && !number_with_comma(tokens_, next().source);
        while (is_list && peek().kind == TokenKind::Comma) {
            advance();
            const Reading item = read_expression(0);
            is_list = item && !has_parameter(**item) && (*item)->kind != Kind::List;
            if (is_list) text += ", " + input_text(**item);
        }
        if (!is_list || peek().kind != TokenKind::End) return misplaced_comma(comma);
        return wrong_at(0, next_, "A list is written in [ ]", text + "]");
    }

    std::unexpected<Problem> misplaced_dots() const {
        return next_is_wrong(
            "... goes between two numbers of a list and stands for those between them, as in "
            "[1, ..., 10]");
    }

    Reading read_name() {
        const std::size_t first = next_;
        const Symbol& name = advance();
        switch (name.meaning) {
            case Meaning::Variable:
                break;
            case Meaning::Parameter:
                return make(Expression{.kind = Kind::Parameter, .name = name.token.text}, first);
            case Meaning::Constant:
                return make(Expression{.kind = Kind::Constant,
                                       .value = name.builtin->value,
                                       .builtin = name.builtin},
                            first);
            case Meaning::Ans:
                return make(Kind::Ans, {}, first);
            case Meaning::Imaginary:
                return make(
                    Expression{
                        .kind = Kind::Complex, .imaginary = 1, .name = std::string(kImaginaryUnit)},
                    first);
            case Meaning::Builtin:
                return read_builtin(name, first);
            case Meaning::Function:
                return name.token.text == "y" ? read_y(first) : read_call(name.token.text, first);
            case Meaning::Integral:
                return read_integral(first);
            case Meaning::Special:
                return name.special->id == SpecialId::Mean ||
                               name.special->id == SpecialId::Variance ||
                               name.special->id == SpecialId::Deviation
                           ? read_moment(*name.special, first)
                           : read_special(*name.special, first);
            case Meaning::Probability:
                return read_probability(first);
            case Meaning::Random:
                return random_as_number(first);
            case Meaning::Choice:  // nothing is before it
                return next_is_wrong("Something is missing here");
            case Meaning::Distribution:
                return wrong_from(first, std::string(kOnlyAfterTilde));
            case Meaning::Differential:  // not reached
                break;
            case Meaning::Unknown:
                if (std::optional<Problem> advice = other_calculator(first)) {
                    return std::unexpected(std::move(*advice));
                }
                if (peek().kind == TokenKind::Open && is_random_alone(next_ + 1) &&
                    (name.token.text == "P" || name.token.text == "Pr")) {
                    return unfinished(std::format("Compare {0} with a number, as in P({0} < 3)",
                                                  symbols_[next_ + 1].random));
                }
                if (peek().kind == TokenKind::Open || peek().kind == TokenKind::Prime) {
                    return read_unknown_call(name.token.text, first);
                }
                break;
        }
        return make(Expression{.kind = Kind::Variable, .name = name.token.text}, first);
    }

    // f(2), where the sheet defines f, and its derivatives f'(2), f''(2) and so on.
    Reading read_call(const std::string& name, std::size_t first) {
        const std::expected<std::string, Problem> called = read_primes(name);
        if (!called) return std::unexpected(called.error());
        if (peek().kind == TokenKind::OpenBracket) {  // f[2]
            const Parts value = read_items();
            if (!value) return std::unexpected(value.error());
            return wrong_from(first, std::format("The value of {} goes in ( )", *called),
                              value->size() > 1
                                  ? ""
                                  : std::format("{}({})", *called, input_text(*value->front())));
        }
        if (peek().kind != TokenKind::Open) return without_value(*called, first);
        const Reading argument = read_value(*called, first);
        if (!argument) return argument;
        return make_call(*called, {*argument}, first);
    }

    // A function without the ( that has to follow it.
    std::unexpected<Problem> without_value(const std::string& called, std::size_t first) const {
        if (peek().kind == TokenKind::End) {
            return unfinished(std::format("{0} needs a value, as in {0}(2)", called));
        }
        return wrong_from(first, std::format("{0} is a function: write {0}(2)", called));
    }

    // The ( … ) behind `called`, a function of one value, which starts at the symbol `first`.
    Reading read_value(const std::string& called, std::size_t first) {
        const Parts values = read_inside(TokenKind::Close);
        if (!values) return std::unexpected(values.error());
        if (values->size() != 1) {
            return too_many_values(first,
                                   std::format("{} takes one value, as in {}(2)", called, called));
        }
        if (peek().kind == TokenKind::Prime) {  // f(2)' is not f'(2)
            return next_is_wrong(std::format("Write the ' before the (, as in {}'(2)", called));
        }
        return values->front();
    }

    // The function that starts at the symbol `first` has more than one value. The comma can also be
    // one of a number, as in f(1,5).
    std::unexpected<Problem> too_many_values(std::size_t first, std::string message) const {
        if (std::optional<Problem> number = number_with_comma(tokens_, symbols_[comma_].source)) {
            return std::unexpected(std::move(*number));
        }
        return wrong_from(first, std::move(message));
    }

    // y', y'' and y(2), where a line such as y = x^2 says what y is. A y' without a ( is at the x
    // of the line, as in a textbook.
    Reading read_y(std::size_t first) {
        const std::expected<std::string, Problem> primes = read_primes("");
        if (!primes) return std::unexpected(primes.error());
        const std::string name = std::string(kCurveOfY) + *primes;
        if (peek().kind != TokenKind::Open) {
            return make_call(name, {read_as(in_integral_ ? "x" : std::string(parameter_))}, first);
        }
        const Reading argument = read_value("y" + *primes, first);
        if (!argument) return argument;
        // y(x + 1) can also be y times x + 1.
        const bool unclear = primes->empty() && (has_parameter(**argument) ||
                                                 has_name(**argument, Kind::Variable, "y"));
        return make_call(unclear ? "y" : name, {*argument}, first);
    }

    // A name that no line defines, as it is read: in an equation about a, x is no Parameter.
    ExpressionPtr read_as(const std::string& name) const {
        return make_name(name == parameter_ ? Kind::Parameter : Kind::Variable, name);
    }

    // g(2) or g'(2), where nothing defines g. The line is read to its end all the same.
    Reading read_unknown_call(const std::string& name, std::size_t first) {
        const std::expected<std::string, Problem> called = read_primes(name);
        if (!called) return std::unexpected(called.error());
        if (name == "y" && *called != name) {
            return std::unexpected(
                Problem{.message = std::format(
                            "For {}, another line has to say what y is, as in y = x^2", *called),
                        .unfinished = true});
        }
        if (peek().kind != TokenKind::Open) return without_value(*called, first);  // g' + 1
        Parts arguments = read_inside(TokenKind::Close);
        if (!arguments) return std::unexpected(arguments.error());
        return make_call(*called, std::move(*arguments), first);
    }

    // The name of a function with the ' after it: f''.
    std::expected<std::string, Problem> read_primes(const std::string& name) {
        const std::size_t first = next_;
        std::string called = name;
        while (peek().kind == TokenKind::Prime) {
            advance();
            called += '\'';
        }
        if (called.size() - name.size() > kMaxDerivativeOrder) {
            return wrong_from(first, std::format("A function can have at most {} ', as in f''(x)",
                                                 kMaxDerivativeOrder));
        }
        return called;
    }

    ExpressionPtr make_call(const std::string& name, std::vector<ExpressionPtr> arguments,
                            std::size_t first) const {
        return make(Expression{.kind = Kind::Call, .name = name, .parts = std::move(arguments)},
                    first);
    }

    // sqrt(2), root(8, 3), sin x, sin^2 x or sin^-1 x. Its name is the symbol `first`.
    Reading read_builtin(const Symbol& name, std::size_t first) {
        const expr::BuiltinInfo& function = *name.builtin;
        if (peek().kind == TokenKind::Prime) {  // sin'(x)
            return next_is_wrong(std::format("For the derivative, write {}(x)'", function.name));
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
        } else if (function.arguments == 1 && starts_bare_argument()) {
            const Reading argument = read_together(name.end);
            if (!argument) return argument;
            arguments.push_back(*argument);
        }
        if (arguments.size() != function.arguments) {
            const std::string_view s = function.arguments == 1 ? "" : "s";
            if (arguments.empty() && peek().kind == TokenKind::End) {
                return unfinished(std::format("{} needs {} value{}, as in {}", function.name,
                                              function.arguments == 1 ? "a" : "two", s,
                                              function.example));
            }
            std::string message = std::format("{} takes {} value{}, as in {}", function.name,
                                              function.arguments, s, function.example);
            const bool with_base = function.id == expr::Builtin::Log && arguments.size() == 2 &&
                                   !is_in_thousands(comma_);  // log(8, 2)
            if (with_base) {
                return wrong_from(first, std::string(kBaseOfLog),
                                  logarithm(first, *arguments[0], input_text(*arguments[1])));
            }
            if (arguments.size() > function.arguments) {
                return too_many_values(first, std::move(message));
            }
            return wrong_from(first, std::move(message));
        }
        if (exponent && is_minus_one(*exponent)) {
            if (const expr::BuiltinInfo* inverse = inverse_of(function.id)) {
                return make_builtin(*inverse, std::move(arguments), first);
            }
        }
        const ExpressionPtr call = make_builtin(function, std::move(arguments), first);
        return exponent ? make(Kind::Power, {call, exponent}, first) : call;
    }

    bool starts_bare_argument() const {
        return peek().kind == TokenKind::Number || peek().kind == TokenKind::Minus ||
               starts_factor();
    }

    // The 2 of sin^2 x: a number, a name or something in parentheses, and no more than that.
    Reading read_exponent_of_name() {
        if (peek().kind != TokenKind::Minus) return read_operand();
        const std::size_t first = next_;
        advance();
        const Reading operand = read_operand();
        if (!operand) return operand;
        return make(Kind::Negate, {*operand}, first);
    }

    // ---- Counting and probability (step 23) ----

    ExpressionPtr make_special(const SpecialFunction& function, std::vector<ExpressionPtr> parts,
                               std::size_t first) const {
        return make(
            Expression{.kind = Kind::Special, .special = &function, .parts = std::move(parts)},
            first);
    }

    // nCr(10, 3), normalcdf(85, 115, 100, 15) or mean(L). Its name is the symbol `first`.
    // Whether the values are those of Σ on other calculators, as in sum(n^2, n, 1, 10).
    static bool goes_through(const std::vector<ExpressionPtr>& values) {
        if (values.size() != 4) return false;
        const Expression& n = *values[1];
        return (n.kind == Kind::Variable || n.kind == Kind::Parameter) &&
               uses_name(*values[0], n.name);
    }
    static bool uses_name(const Expression& e, const std::string& name) {
        if ((e.kind == Kind::Variable || e.kind == Kind::Parameter) && e.name == name) return true;
        return std::ranges::any_of(
            e.parts, [&name](const ExpressionPtr& part) { return uses_name(*part, name); });
    }
    // The first of these values with [1...10] in the place of n: [1...10]^2
    static std::string with_list(const std::vector<ExpressionPtr>& values) {
        const auto list = std::make_shared<const Expression>(Expression{
            .kind = Kind::Variable,
            .name = std::format("[{}...{}]", input_text(*values[2]), input_text(*values[3]))});
        const auto replaced = [&](const auto& self, const ExpressionPtr& e) -> ExpressionPtr {
            const bool named = e->name == values[1]->name;
            if (named && e->kind == values[1]->kind) return list;
            const ExpressionPtr changed =
                with_parts(e, e->parts.size(),
                           [&self](const ExpressionPtr& part) { return self(self, part); });
            if (!named || e->kind != Kind::Call) return changed;
            return std::make_shared<const Expression>(  // n(n + 1) is n times n + 1
                Expression{.kind = Kind::Multiply, .parts = {list, changed->parts[0]}});
        };
        return input_text(*replaced(replaced, values[0]));
    }

    Reading read_special(const SpecialFunction& function, std::size_t first) {
        const bool list = takes_list(function.id);
        const std::string needs = what_it_takes(function);
        const bool takes_one = takes_matrix(function.id) || (list && function.least == 1);
        if (takes_one && peek().kind == TokenKind::OpenBracket) {  // mean[3, 5, 8]
            const std::size_t open = next_;
            Parts items = read_items();
            if (!items) return std::unexpected(items.error());
            return make_special(function, {make(Kind::List, std::move(*items), open)}, first);
        }
        if (is_written_bare(function.id) && starts_bare_argument() && symbols_[first].end > next_) {
            const Reading argument = read_together(symbols_[first].end);  // det A
            if (!argument) return argument;
            return make_special(function, {*argument}, first);
        }
        if (peek().kind != TokenKind::Open) {
            if (peek().kind == TokenKind::End) return unfinished(needs);
            return wrong_from(first, needs);
        }
        const bool outside = std::exchange(in_list_function_, in_list_function_ || list);
        Parts values = read_inside(TokenKind::Close);
        in_list_function_ = outside;
        if (!values) return std::unexpected(values.error());
        if (function.id == SpecialId::Sum && goes_through(*values)) {
            return wrong_from(first,
                              std::format("For a sum over {} from {} to {}, use a list",
                                          shown_name((*values)[1]->name), input_text(*(*values)[2]),
                                          input_text(*(*values)[3])),
                              std::format("sum({})", with_list(*values)));
        }
        if (values->size() > function.most) return too_many_values(first, needs);
        if (values->size() < function.least) {
            if (symbols_[next_ - 1].token.kind != TokenKind::Close) return unfinished(needs);
            return wrong_from(first, needs);
        }
        return make_special(function, std::move(*values), first);
    }

    // The (X) of E(X)
    Reading read_moment(const SpecialFunction& function, std::size_t first) {
        advance();
        const std::string x = advance().random;
        advance();
        return make(Expression{.kind = Kind::Special, .name = x, .special = &function}, first);
    }

    // P(85 < X < 115), whose P is the symbol `first`. The symbols say which name in it is X.
    Reading read_probability(std::size_t first) {
        static constexpr std::string_view kExample = "P(85 < X < 115)";
        open_.push_back(advance().token.kind);
        const bool outside = std::exchange(in_probability_, true);
        std::vector<ExpressionPtr> sides;  // null for X
        std::vector<TokenKind> signs;
        std::string x;
        bool in_bars = false;  // |X|
        while (true) {
            if (x.empty() && is_random_alone(next_)) {
                x = advance().random;
                sides.push_back(nullptr);
            } else if (const std::size_t place = random_in_bars(next_); x.empty() && place > 0) {
                x = symbols_[place].random;
                next_ = place + 2;
                sides.push_back(nullptr);
                in_bars = true;
            } else {
                const Reading side = read_expression(0);
                if (!side) return side;
                sides.push_back(*side);
            }
            if (!is_comparison(peek().kind) && peek().kind != TokenKind::Equals) break;
            signs.push_back(advance().token.kind);
        }
        in_probability_ = outside;
        if (peek().kind == TokenKind::Bar) {
            return next_is_wrong("P( ) with a | in it cannot be calculated yet");
        }
        if (peek().kind != TokenKind::Close && peek().kind != TokenKind::End) {
            return unexpected_after_operand();
        }
        advance();
        open_.pop_back();
        if (x.empty()) {
            return wrong_from(first, "One side has to be a random variable, as in P(X < 3)");
        }
        const std::size_t at =
            static_cast<std::size_t>(std::ranges::find(sides, nullptr) - sides.begin());
        const auto rises = [](TokenKind sign) {
            return sign == TokenKind::Less || sign == TokenKind::LessEqual;
        };
        Expression result{.kind = Kind::Special, .name = x};
        if (in_bars) {
            if (signs.size() != 1 || signs[0] == TokenKind::Equals) {
                return wrong_from(
                    first, std::format("Compare |{0}| with one number, as in P(|{0}| < 2)", x));
            }
            // P(|X| < 2) is P(-2 < X < 2), and P(|X| > 2) is 1 - P(-2 <= X <= 2).
            if (too_many_operators() || too_many_operators()) return too_complicated();
            const ExpressionPtr& number = sides[1 - at];
            const bool inside = rises(signs[0]) == (at == 0);
            const bool counts =
                signs[0] == TokenKind::LessEqual || signs[0] == TokenKind::GreaterEqual;
            result.special = &special(SpecialId::Between);
            result.with_from = result.with_to = inside == counts;
            result.parts = {make(Kind::Negate, {number}, first), number};
            ExpressionPtr between = make(std::move(result), first);
            if (inside) return between;
            const auto one =
                std::make_shared<const Expression>(Expression{.value = 1, .name = "1"});
            return make(Kind::Subtract, {one, std::move(between)}, first);
        }
        if (signs == std::vector{TokenKind::Equals}) {  // P(X = 3)
            result.special = &special(SpecialId::Exactly);
            result.parts = {sides[1 - at]};
            return make(std::move(result), first);
        }
        if (signs.size() > 2 || std::ranges::contains(signs, TokenKind::Equals) ||
            (signs.size() == 2 && at != 1)) {
            return wrong_from(first, std::format("Write X once, as in P(X = 3) or {}", kExample));
        }
        if (signs.size() == 2 && rises(signs[0]) != rises(signs[1])) {
            return wrong_from(
                first, std::format("Both signs have to point the same way, as in {}", kExample));
        }
        // From left to right, the numbers rise with <. The one before X is `from` then.
        const auto no_end = [](double value) {
            return std::make_shared<const Expression>(Expression{.value = value});
        };
        constexpr double kInfinity = std::numeric_limits<double>::infinity();
        ExpressionPtr from = no_end(-kInfinity);
        ExpressionPtr to = no_end(kInfinity);
        for (std::size_t i = 0; i < signs.size(); ++i) {
            const bool before = i < at;  // the number is before X
            const bool counts =
                signs[i] == TokenKind::LessEqual || signs[i] == TokenKind::GreaterEqual;
            const ExpressionPtr& number = sides[before ? i : i + 1];
            if (before == rises(signs[i])) {
                from = number;
                result.with_from = counts;
            } else {
                to = number;
                result.with_to = counts;
            }
        }
        result.special = &special(SpecialId::Between);
        result.parts = {from, to};
        return make(std::move(result), first);
    }

    // Whether the symbol `i` is the X of a P( ), with a sign, a | or the ) behind it.
    bool is_random_alone(std::size_t i) const {
        if (symbols_[i].token.kind != TokenKind::Word || symbols_[i].meaning != Meaning::Random) {
            return false;
        }
        const TokenKind behind = symbols_[i + 1].token.kind;
        return is_comparison(behind) || behind == TokenKind::Equals || behind == TokenKind::Bar ||
               behind == TokenKind::Close || behind == TokenKind::End;
    }

    // The X of |X| or abs(X), which starts at the symbol `i`; or 0.
    std::size_t random_in_bars(std::size_t i) const {
        const bool bar = symbols_[i].token.kind == TokenKind::Bar;
        const bool abs = symbols_[i].token.kind == TokenKind::Word &&
                         symbols_[i].meaning == Meaning::Builtin &&
                         symbols_[i].builtin->id == expr::Builtin::Abs &&
                         symbols_[i + 1].token.kind == TokenKind::Open;
        const std::size_t x = i + (bar ? 1 : 2);
        const bool found = (bar || abs) && is_random_alone(x) &&
                           symbols_[x + 1].token.kind == (bar ? TokenKind::Bar : TokenKind::Close);
        return found ? x : 0;
    }

    // X in a formula: it is no number.
    std::unexpected<Problem> random_as_number(std::size_t first) const {
        const std::string& x = symbols_[first].random;
        if (in_probability_) {
            return wrong_from(
                first,
                std::format("Write {0} alone between the signs, as in P(85 < {0} < 115)", x));
        }
        return wrong_from(
            first,
            std::format("{0} is a random variable: write P({0} < 3), E({0}) or stdev({0})", x));
    }

    // ---- Integrals (step 20) ----

    // ∫(x^2, 0, 1), after the ∫ or int, which is the symbol `first`. Also ∫(x^2 dx, 0, 1), with the
    // d of what it is over, and ∫(x^2, x, 0, 1), as fnInt on a TI-84. Without dx, it is over x; or
    // if there is no x in it, over the one name that no line defines: ∫(4.9t^2, 0, 2) is over t.
    Reading read_integral(std::size_t first) {
        static constexpr std::string_view kExample = "∫(x^2, 0, 1)";
        if (peek().kind == TokenKind::End) {
            return unfinished(std::format("Write an integral as {}", kExample));
        }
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
            std::string message = std::format("An integral needs its two ends, as in {}", kExample);
            if (!closed) return unfinished(std::move(message));
            return wrong(std::move(message));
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
            (four && parts[1]->kind != Kind::Variable && parts[1]->kind != Kind::Parameter &&
             parts[1]->kind != Kind::Complex)) {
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
            integrand = with_name_as(
                integrand, read_as("y")->kind, "y",
                std::make_shared<const Expression>(Expression{
                    .kind = Kind::Call, .name = std::string(kCurveOfY), .parts = {read_as("x")}}));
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
        if (*variable == kImaginaryUnit) {  // ∫(i^2 di, 0, 1), where it is only a name
            integrand = with_name_as(integrand, Kind::Complex, *variable,
                                     make_name(Kind::Variable, *variable));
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
        return make(
            Expression{.kind = Kind::Integral, .name = *variable, .parts = {integrand, from, to}},
            first);
    }

    // dx, or the ·dx of x^2·dx: returns its letter. Nothing if there is none here.
    std::optional<std::string> read_differential() {
        if (peek().kind == TokenKind::Times && symbols_[next_ + 1].is_differential()) advance();
        if (!next().is_differential()) return std::nullopt;
        advance();  // the d
        return advance().token.text;
    }

    // What to say to a name from another calculator, if nothing in the sheet has it. It is the
    // symbol `first`, which was just read. Nothing for other names.
    std::optional<Problem> other_calculator(std::size_t first) {
        const std::string_view name = symbols_[first].token.text;
        const auto advice = [&](std::string message, std::string instead = {}) {
            return wrong_at(first, first + 1, std::move(message), std::move(instead)).error();
        };
        const bool has_values = peek().kind == TokenKind::Open;
        if (name == "fnInt" || (has_values && (name == "integral" || name == "integrate"))) {
            return advice("An integral is written with int or ∫", "int");
        }
        if (name == "infinity" || name == "inf") return advice("infinity cannot be used yet");
        if (name == "nDeriv") return advice("For a derivative, write f(x) = x^2, then f'(3)");
        if (has_values && (name == "derivative" || name == "diff")) {
            return written_as(first, kDerivative, kAsDerivative, "(x)'");
        }
        if (name == "solve") {
            return advice("To solve an equation, write it on a line, as in x^2 = 2");
        }
        if (name == "d" || name == "dy") return derivative_as_fraction(first);
        if (has_values && (name == "corr" || name == "correlation" || name == "linreg")) {
            return advice("For r, fit a line to a table, as in y ~ m x + b");
        }
        if (has_values && (name == "length" || name == "len")) {
            return advice(
                "Write count(L) for how many numbers a list has, or norm(u) for the length of a "
                "vector");
        }
        if (has_values && std::ranges::contains(kNotYet, name)) {
            std::string message = std::format("{} cannot be used yet", name);
            if (name != "seq") return advice(std::move(message));
            const Parts values = read_inside(TokenKind::Close);
            if (!values || !goes_through(*values)) return advice(std::move(message));
            return wrong_from(first, std::move(message), with_list(*values)).error();
        }
        for (const auto& [function, formula] : kWrittenAs) {
            if (name != function) continue;
            const std::size_t behind_name = next_;
            std::string written(formula);
            if (peek().kind == TokenKind::Caret && is_sum(formula)) {
                written = std::format("({})", formula);
            }
            if (peek().kind == TokenKind::Caret) {  // sec^2(x), and sec²(x), which is sec^(2)(x)
                const bool inside = symbols_[next_ + 1].token.kind == TokenKind::Open;
                const std::size_t exponent = next_ + (inside ? 2 : 1);
                if (symbols_[exponent].token.kind == TokenKind::Number &&
                    (!inside || symbols_[exponent + 1].token.kind == TokenKind::Close)) {
                    written += "^" + symbols_[exponent].token.text;
                    next_ = exponent + (inside ? 2 : 1);
                }
            }
            if (peek().kind == TokenKind::Number || starts_factor()) {
                return written_as(first, std::format("{} cannot be used yet", name),
                                  std::format(". Write {}", written), written);
            }
            next_ = behind_name;  // without a value, it can be a number that is not defined yet
        }
        // log2(8), and sin2(x), which could be sin(2x) or sin²(x)
        const std::size_t first_digit = name.find_first_of("0123456789");
        if (first_digit == std::string_view::npos) return std::nullopt;
        const std::string_view after = name.substr(first_digit);
        const std::string_view digits = after.substr(0, after.find_first_not_of("0123456789"));
        const std::string_view before = name.substr(0, first_digit);
        if (before.ends_with("log")) {
            if (name == "log10") return advice(std::string(kBaseOfLog), "log");
            if (digits == "10") return advice("The base of log is 10 already: write log(100)");
            const std::string message =
                std::format("For a logarithm with base {}, write ln(8)/ln({})", digits, digits);
            if (!has_values || digits.size() < after.size()) return advice(message);
            const Parts values = read_inside(TokenKind::Close);
            if (!values || values->size() != 1) return advice(message);
            return wrong_from(first, std::format("{} cannot be used yet", name),
                              logarithm(first, *values->front(), digits))
                .error();
        }
        const expr::BuiltinInfo* const function = find_known_name(before);
        if (function == nullptr || function->arguments != 1 || digits.size() < after.size()) {
            return std::nullopt;
        }
        return advice(std::format("Write {}({}x) or {}(x)^{}", before, digits, before, digits));
    }

    // What to say to a function that can only be written as `formula`, a formula with (x). Its name
    // is the symbol `first`, and its value is next. If that has something wrong itself, there is
    // nothing to write instead, but `advice` for the message.
    Problem written_as(std::size_t first, std::string_view message, std::string_view advice,
                       std::string_view formula) {
        std::string value;
        if (peek().kind == TokenKind::Open) {
            const Parts values = read_inside(TokenKind::Close);
            if (values && values->size() == 1) value = input_text(*values->front());
        } else {
            const std::size_t first_factor = next_;
            Reading read = read_together(next_);
            // sec 2x, but not sec x tan x
            while (read && starts_factor() && !peek().space && !too_many_operators()) {
                const Reading factor = read_expression(kExponent.right);
                read = factor ? make(Kind::Multiply, {*read, *factor}, first_factor) : factor;
            }
            if (read) value = input_text(**read);
        }
        if (value.empty()) {
            return wrong_at(first, first + 1, std::format("{}{}", message, advice)).error();
        }
        std::string text(formula);
        if (text.starts_with("(x)") && value.find_first_of(" +-*/^()[],;") == std::string::npos) {
            text.replace(0, 3, value);  // A^-1, without the ( ) of (A B)^-1
        } else {
            for (std::size_t at = 0; (at = text.find("(x)", at)) != std::string::npos;) {
                text.replace(at + 1, 1, value);
                at += value.size() + 2;
            }
        }
        return wrong_from(first, std::string(message), in_place_from(first, text, is_sum(formula)))
            .error();
    }

    // The logarithm of `value` with a base of its own, for the place of the symbols from `first`
    // up to the next one: ln(8)/ln(2).
    std::string logarithm(std::size_t first, const Expression& value, std::string_view base) const {
        return in_place_from(first, std::format("ln({})/ln({})", input_text(value), base));
    }

    // `text`, which has a / perhaps or is a sum, as it can be written in the place of the symbols
    // from `first` up to the next one: in ( ), if what is beside it would only take a part of it.
    std::string in_place_from(std::size_t first, const std::string& text, bool sum = false) const {
        const auto is_apart = [](const Symbol& symbol) {
            switch (symbol.token.kind) {
                case TokenKind::End:
                case TokenKind::Equals:
                case TokenKind::Plus:
                case TokenKind::Minus:
                case TokenKind::Open:
                case TokenKind::Close:
                case TokenKind::OpenBracket:
                case TokenKind::CloseBracket:
                case TokenKind::Comma:
                    return true;
                default:
                    return false;
            }
        };
        const bool behind_minus =
            first > 0 && symbols_[first - 1].token.kind == TokenKind::Minus;  // 5 - IQR(L)
        const bool fits =
            (!sum && !text.contains('/')) || ((first == 0 || is_apart(symbols_[first - 1])) &&
                                              is_apart(next()) && !(sum && behind_minus));
        return fits ? text : "(" + text + ")";
    }

    // d/dx x^2 and dy/dx, whose d or dy is the symbol `first`. Nothing for another d.
    std::optional<Problem> derivative_as_fraction(std::size_t first) {
        if (peek().kind != TokenKind::Divide) return std::nullopt;
        if (is_word(symbols_[next_ + 1].token, "d" + std::string(parameter_))) {
            next_ += 2;  // d/dx (x^2 + 1), as dx(…) can be a function
        } else if (is_word(symbols_[next_ + 1].token, "d") &&
                   is_word(symbols_[next_ + 2].token, parameter_)) {
            next_ += 3;
        } else {
            return std::nullopt;
        }
        if (symbols_[first].token.text == "dy") {
            return wrong_from(first, "The derivative of y is written y'", "y'").error();
        }
        const std::size_t end = next_;
        const Reading operand = read_expression(kProduct.left);
        if (!operand) {
            return wrong_at(first, end, std::format("{}{}", kDerivative, kAsDerivative)).error();
        }
        return wrong_from(first, std::string(kDerivative), "(" + input_text(**operand) + ")'")
            .error();
    }

    // What to say when a complete expression is followed by something that cannot come next.
    std::unexpected<Problem> unexpected_after_operand() const {
        switch (peek().kind) {
            case TokenKind::Close:
            case TokenKind::CloseBracket:
                return no_open_for_close();
            case TokenKind::Dots:
                return misplaced_dots();
            case TokenKind::Comma:
                return misplaced_comma(next_);
            case TokenKind::Semicolon:
                return misplaced_semicolon();
            case TokenKind::Number: {
                const Token& before = symbols_[next_ - 1].token;
                const bool raised =
                    next_ > 1 && symbols_[next_ - 2].token.kind == TokenKind::Caret;  // x^2 4
                if (raised ||
                    (before.kind != TokenKind::Number && before.kind != TokenKind::Word)) {
                    return wrong(std::format("Something is missing before {}", peek().text));
                }
                if (is_in_brackets() && before.kind == TokenKind::Number) {  // [1 2; 3 4]
                    return wrong_at(
                        next_ - 1, next_ + 1,
                        std::format("Between {} and {} goes a comma", before.text, peek().text),
                        std::format("{}, {}", before.text, peek().text));
                }
                return wrong(std::format("Something is missing between {} and {}",
                                         shown_name(before.text), peek().text));
            }
            case TokenKind::Prime:
                return misplaced_prime();
            case TokenKind::Equals:
                return next_is_wrong(std::string(kOnlyOneEquals));
            case TokenKind::Tilde:
                return next_is_wrong(std::string(kOnlyForFits));
            default:
                if (is_comparison(peek().kind)) return inequality();
                return wrong("Something is missing here");
        }
    }

    std::unexpected<Problem> inequality() const {
        return next_is_wrong(
            "Inequalities cannot be drawn yet. < and > give the range of an equation, as in "
            "x^2 = 2, x > 0");
    }

    bool is_in_brackets() const { return !open_.empty() && open_.back() == TokenKind::OpenBracket; }
    std::unexpected<Problem> misplaced_semicolon() const {
        return next_is_wrong("A ; goes before the next row of a matrix, as in [2, 1; 1, −1]");
    }

    std::unexpected<Problem> no_open_for_close() const {
        return next_is_wrong(peek().kind == TokenKind::Close ? "There is no ( for this )"
                                                             : "There is no [ for this ]");
    }
    std::unexpected<Problem> misplaced_prime() const {
        return next_is_wrong("A ' goes after a function or a ), as in f'(x) and (x^2)'");
    }
    // Whether the symbol `comma` is the first one of 1,000, not of 2,5 or of two values.
    bool is_in_thousands(std::size_t comma) const {
        const auto number = number_with_comma(tokens_, symbols_[comma].source);
        return number && number->instead[symbols_[comma - 1].token.text.size()] != '.';
    }
    // The comma is the symbol `comma`.
    std::unexpected<Problem> misplaced_comma(std::size_t comma) const {
        if (std::optional<Problem> number = number_with_comma(tokens_, symbols_[comma].source)) {
            return std::unexpected(std::move(*number));
        }
        const std::size_t end = symbols_.size() - 1;
        const auto is_part_of_range = [](const Symbol& symbol) {
            return is_comparison(symbol.token.kind);
        };
        if (open_.empty() &&
            std::ranges::any_of(std::span(symbols_).subspan(comma), is_part_of_range)) {
            return wrong_at(comma, end,
                            "Only an equation can have a range yet, as in x^2 = 2, x > 0");
        }
        return wrong_at(comma, comma + 1,
                        "A comma only goes between the values of a function, as in root(8, 3)");
    }

    // Counts one more operator. With too many, the tree would be too deep.
    bool too_many_operators() { return ++operators_ > expr::kMaxOperators; }
    static std::unexpected<Problem> too_complicated() {
        return wrong("This line is too complicated");
    }

    static constexpr std::string_view kOnlyOneEquals =
        "Between two equations goes a comma, as in x + y = 5, x − y = 1";
    static constexpr std::string_view kOnlyForFits =
        "~ goes between a column of a table and a formula for it, as in y ~ m x + b";
    static constexpr std::string_view kOnlyAfterTilde =
        "A distribution has a line of its own, as in X ~ N(100, 15)";
    static constexpr std::string_view kDerivative = "A derivative is written with a '";
    static constexpr std::string_view kAsDerivative = ", as in (x^2)'";
    static constexpr std::string_view kBaseOfLog = "log always has the base 10";
    static constexpr std::string_view kLastNumber =
        "After ... goes the last number of the list, as in [1, ..., 10]";

    std::span<const Token> tokens_;
    std::vector<Symbol> symbols_;
    const Names* names_;
    std::string_view parameter_;
    bool in_integral_ = false;
    bool in_probability_ = false;    // between the ( and ) of P( )
    bool in_list_function_ = false;  // in sum( ), where x can be a column of a table
    std::size_t next_ = 0;           // index of the next symbol to read
    std::size_t comma_ = 0;          // the first comma of the last ( … ) that was read
    std::vector<TokenKind> open_;  // the ( [ and | that are not closed yet, the last one at the end
    std::size_t depth_ = 0;        // operands that are inside each other
    std::size_t operators_ = 0;
};

}  // namespace

const expr::BuiltinInfo* find_known_name(std::string_view name, bool any_case) {
    if (name == "π") return expr::find_builtin("pi");
    if (name == "lg") return expr::find_builtin("log");  // as many textbooks write it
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
    return Parser(tokens, names, parameter).read();
}

std::optional<Problem> number_with_comma(std::span<const Token> tokens, std::size_t comma) {
    constexpr std::string_view kDigits = "0123456789";
    // Whether a number is right behind the comma `k`.
    const auto goes_on = [tokens](std::size_t k) {
        return k + 1 < tokens.size() && tokens[k].kind == TokenKind::Comma && !tokens[k].space &&
               tokens[k + 1].kind == TokenKind::Number && !tokens[k + 1].space;
    };
    if (comma == 0 || !goes_on(comma)) return std::nullopt;
    const Token& first = tokens[comma - 1];
    if (first.kind != TokenKind::Number ||
        first.text.find_first_not_of(kDigits) != std::string::npos) {
        return std::nullopt;
    }
    // 1,000 or 1,234,567.5: groups of three digits
    std::string number = first.text;
    std::size_t last = comma - 1;
    if (first.text.size() <= 3 && first.text[0] != '0') {
        for (std::size_t k = comma; goes_on(k); k += 2) {
            const std::string& group = tokens[k + 1].text;
            const std::size_t digits = std::min(group.find_first_not_of(kDigits), group.size());
            if (digits != 3 || (group.size() > 3 && group[3] != '.')) break;
            number += group;
            last = k + 1;
            if (group.size() > 3) break;  // the last group, with a point
        }
    }
    Problem problem{.from = first.from};
    if (last >= comma) {
        problem.message = "Write numbers without commas";
    } else {  // 2,5
        const Token& behind = tokens[comma + 1];
        const bool more = goes_on(comma + 2);  // 1,2,3
        if (more || behind.text.find_first_not_of(kDigits) != std::string::npos) {
            return std::nullopt;
        }
        number += "." + behind.text;
        last = comma + 1;
        problem.message = "Write a point, not a comma";
    }
    problem.to = tokens[last].to;
    problem.instead = std::move(number);
    return problem;
}

}  // namespace calc::sheet
