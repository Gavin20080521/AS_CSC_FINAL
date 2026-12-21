#include "calc/sheet/reader.hpp"

#include <algorithm>
#include <cstddef>
#include <format>
#include <limits>
#include <optional>
#include <utility>

#include "calc/expr/limits.hpp"
#include "calc/expr/utf8.hpp"
#include "calc/sheet/derivative.hpp"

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

// ---- Names ----

enum class Meaning { Unknown, Variable, Parameter, Constant, Ans, Builtin, Function, Integral };

// A token of the expression. A word that is several names written together, such as ax, has
// become one piece for each name.
struct Piece {
    Token token{};
    Meaning meaning = Meaning::Unknown;          // of a Word
    const expr::BuiltinInfo* builtin = nullptr;  // Constant, Ans and Builtin
    std::size_t source = 0;                      // the token that it is, or a piece of
};

std::size_t count_letters(std::string_view text) {
    return static_cast<std::size_t>(
        std::ranges::count_if(text, [](char byte) { return !expr::is_continuation_byte(byte); }));
}

// Finds out what the words of an expression mean.
class NameFinder {
  public:
    NameFinder(const Names& names, std::string_view parameter)
        : names_(&names), parameter_(parameter) {}

    std::vector<Piece> pieces_of(std::span<const Token> tokens) const {
        std::vector<Piece> pieces;
        for (std::size_t i = 0; i < tokens.size(); ++i) {
            const Token& token = tokens[i];
            const std::size_t first = pieces.size();
            if (token.kind != TokenKind::Word) {
                pieces.push_back({token});
            } else if (token.text == "int") {  // ∫, which no line can define
                pieces.push_back({token, Meaning::Integral});
            } else {
                // Only a function can come before a (, so there f is f even if f is also the name
                // of the parameter. A ' belongs to a function too.
                const bool called = tokens[i + 1].kind == TokenKind::Open ||  // End is the last
                                    tokens[i + 1].kind == TokenKind::Prime;
                add_word(token, called, pieces);
            }
            for (std::size_t k = first; k < pieces.size(); ++k) pieces[k].source = i;
        }
        return pieces;
    }

  private:
    Piece piece(const Token& token, bool called) const {
        if (called && names_->functions.contains(token.text)) return {token, Meaning::Function};
        if (token.text == parameter_) return {token, Meaning::Parameter};
        if (names_->variables.contains(token.text)) return {token, Meaning::Variable};
        if (names_->functions.contains(token.text)) return {token, Meaning::Function};
        const expr::BuiltinInfo* builtin = find_known_name(token.text);
        if (builtin == nullptr) return {token, Meaning::Unknown};
        if (builtin->id == expr::Builtin::Ans) return {token, Meaning::Ans, builtin};
        return {token, builtin->arguments == 0 ? Meaning::Constant : Meaning::Builtin, builtin};
    }

    void add_word(const Token& word, bool called, std::vector<Piece>& pieces) const {
        const Piece whole = piece(word, called);
        if (whole.meaning != Meaning::Unknown) {
            pieces.push_back(whole);
            return;
        }
        if (const expr::BuiltinInfo* builtin = find_known_name(word.text, true)) {  // Sin, PI
            Token token = word;
            token.text = builtin->name;
            pieces.push_back(piece(token, called));
            return;
        }
        const std::vector<std::size_t> lengths = cut(word.text, called);
        if (lengths.empty()) {
            pieces.push_back(whole);
            return;
        }
        std::size_t begin = 0;
        for (const std::size_t length : lengths) {
            Token token = word;
            token.text = word.text.substr(begin, length);
            begin += length;
            pieces.push_back(piece(token, called && begin == word.text.size()));
        }
    }

    // Cuts a word into as few names as possible: xsinx into x, sin and x. One letter that is no
    // name yet can be left over: mx is m and x, also when nothing defines m. Returns how long each
    // piece is, or nothing if the word is not made of names.
    std::vector<std::size_t> cut(std::string_view word, bool called) const {
        constexpr std::size_t kLongest = 64;      // bytes of one name
        constexpr std::size_t kLeftOver = 10000;  // the cost of a letter that is no name
        constexpr std::size_t kNever = std::numeric_limits<std::size_t>::max();
        const std::size_t size = word.size();
        const auto meaning = [&](std::size_t begin, std::size_t length) {
            const Token part{TokenKind::Word, std::string(word.substr(begin, length))};
            return piece(part, called && begin + length == size).meaning;
        };
        std::vector<std::size_t> cost(size + 1, kNever);  // from here to the end: 1 for each name
        std::vector<std::size_t> first(size + 1, 0);      // the length of the first piece
        cost[size] = 0;
        for (std::size_t i = size; i-- > 0;) {
            const std::size_t single = letter_with_digits(word, i);
            for (std::size_t length = std::min(size - i, kLongest); length > 0; --length) {
                const std::size_t rest = cost[i + length];
                if (rest == kNever) continue;
                const Meaning found = meaning(i, length);
                const bool is_last = i + length == size;
                const bool is_name =
                    found != Meaning::Unknown && (found != Meaning::Function || is_last);
                if (!is_name && length != single) continue;
                const std::size_t total = rest + (is_name ? 1 : kLeftOver);
                if (total >= cost[i]) continue;
                cost[i] = total;
                first[i] = length;
            }
        }
        if (cost[0] == kNever || cost[0] >= 2 * kLeftOver) return {};

        std::vector<std::size_t> lengths;
        bool next_to_value = false;  // whether x, a variable or pi is in the word
        Meaning last = Meaning::Unknown;
        for (std::size_t i = 0; i < size; i += first[i]) {
            last = meaning(i, first[i]);
            next_to_value |= last == Meaning::Variable || last == Meaning::Parameter ||
                             word.substr(i, first[i]) == "pi";
            lengths.push_back(first[i]);
        }
        // A letter that is left over must make sense: in mx and in ksin(x), but not in cost, which
        // is not cos(t), and not in max(2).
        const bool calls_function = last == Meaning::Function || last == Meaning::Builtin;
        if (cost[0] >= kLeftOver &&
            (lengths.size() > 3 || !(called ? calls_function : next_to_value))) {
            return {};
        }
        // A longer word of single letters only, such as area, is a name that is not defined, and
        // not a times r times e times a.
        if (count_letters(word) >= 4 && lengths.size() == count_letters(word)) return {};
        return lengths;
    }

    // How long the letter at word[i] is, with the digits after it: 2 for v0. 0 if there is none.
    static std::size_t letter_with_digits(std::string_view word, std::size_t i) {
        const auto is_digit = [](char byte) { return byte >= '0' && byte <= '9'; };
        if (is_digit(word[i]) || word[i] == '_' || expr::is_continuation_byte(word[i])) return 0;
        std::size_t end = i + 1;
        while (end < word.size() && expr::is_continuation_byte(word[end])) ++end;
        while (end < word.size() && is_digit(word[end])) ++end;
        return end - i;
    }

    const Names* names_;
    std::string_view parameter_;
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
constexpr Power kProduct{20, 21};  // also where the sign is left out, so 1/2x is (1/2)x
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

// Whether a name is one letter, maybe with digits after it: x, t, θ, x1. The x of dx.
bool is_one_letter(std::string_view name) {
    if (name.empty() || (name[0] >= '0' && name[0] <= '9') || name[0] == '_') return false;
    const std::size_t length = expr::decode_utf8(name, 0).length;
    return std::ranges::all_of(name.substr(length), [](char c) { return c >= '0' && c <= '9'; });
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

// The expression, with the Variable `name` as its Parameter: t in 4.9t^2, for ∫(4.9t^2, 0, 2).
ExpressionPtr with_variable_as_parameter(const ExpressionPtr& e, std::string_view name) {
    if (e->kind == Kind::Variable && e->name == name) return make_name(Kind::Parameter, e->name);
    if (!has_name(*e, Kind::Variable, name)) return e;
    Expression copy = *e;
    for (ExpressionPtr& part : copy.parts) part = with_variable_as_parameter(part, name);
    return std::make_shared<const Expression>(std::move(copy));
}

class Parser {
  public:
    Parser(std::vector<Piece> pieces, const Names& names, std::string_view parameter)
        : pieces_(std::move(pieces)), names_(&names), parameter_(parameter) {}

    // All of the tokens, as one expression.
    Reading read() {
        Reading expression = read_expression(0);
        if (expression && peek().kind != TokenKind::End) return unexpected_after_operand();
        return expression;
    }

  private:
    using Parts = std::expected<std::vector<ExpressionPtr>, Problem>;

    const Piece& next() const { return pieces_[next_]; }
    const Token& peek() const { return next().token; }
    const Piece& advance() {  // never past End
        const Piece& piece = pieces_[next_];
        if (piece.token.kind != TokenKind::End) ++next_;
        return piece;
    }

    // An expression whose operators hold at least as tightly as `least`.
    Reading read_expression(int least) {
        Reading left = read_operand();
        while (left) {
            const bool together = starts_factor();  // 2x: the * is left out
            const std::optional<Operator> op =
                together ? Operator{Kind::Multiply, kProduct} : operator_of(peek().kind);
            if (!op || op->power.left < least) break;
            if (!together) advance();
            if (too_many_operators()) return too_complicated();
            Reading right = read_expression(op->power.right);
            if (!right) return right;
            left = make(op->kind, {*left, *right});
        }
        return left;
    }

    // Whether the next token starts something that multiplies what was just read. A number does
    // so only after a ): (1+2)3 is fine, but x 2 can also be a ^ that was forgotten.
    bool starts_factor() const {
        switch (peek().kind) {
            case TokenKind::Word:
            case TokenKind::Open:
            case TokenKind::Root:
            case TokenKind::Integral:
                return true;
            case TokenKind::Number:
                return next_ > 0 && pieces_[next_ - 1].token.kind == TokenKind::Close;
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
        --depth_;
        return operand;
    }

    Reading read_any_operand() {
        switch (peek().kind) {
            case TokenKind::Number: {
                const Token& number = advance().token;
                return std::make_shared<const Expression>(
                    Expression{.value = number.value, .name = number.text});
            }
            case TokenKind::Word:
                return read_name();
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
            case TokenKind::Root: {  // √2x is √2 times x, and √x² is the root of x²
                const expr::BuiltinInfo& root = *expr::find_builtin(advance().token.text);
                const Reading operand = read_expression(kExponent.right);
                if (!operand) return operand;
                return make_builtin(root, {*operand});
            }
            case TokenKind::Open: {
                const Parts inside = read_inside(TokenKind::Close);
                if (!inside) return std::unexpected(inside.error());
                if (inside->size() != 1) return misplaced_comma();
                return inside->front();
            }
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
            case TokenKind::Close:
                return next_ > 0 && pieces_[next_ - 1].token.kind == TokenKind::Open
                           ? std::unexpected(Problem{"There is nothing between ( and )", true})
                           : wrong("Something is missing before )");
            default:
                return wrong("Something is missing between two signs");
        }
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
        const Piece& name = advance();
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
                return read_builtin(*name.builtin);
            case Meaning::Function:
                return read_call(name.token.text);
            case Meaning::Integral:
                return read_integral();
            case Meaning::Unknown:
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
        Parts arguments = read_inside(TokenKind::Close);
        if (!arguments) return std::unexpected(arguments.error());
        if (arguments->size() != 1) {
            return wrong(std::format("{} takes one value, as in {}(2)", *called, *called));
        }
        return make_call(*called, std::move(*arguments));
    }

    // g(2) or g'(2), where nothing defines g. The line is read to its end all the same.
    Reading read_unknown_call(const std::string& name) {
        const std::expected<std::string, Problem> called = read_primes(name);
        if (!called) return std::unexpected(called.error());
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
    Reading read_builtin(const expr::BuiltinInfo& function) {
        if (peek().kind == TokenKind::Prime) {  // sin'(x): only functions of the sheet have a '
            return wrong(
                std::format("For the derivative, write f(x) = {}(x), then f'(x)", function.name));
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
            const Reading argument = read_bare_argument();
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

    // What sin takes when it has no parentheses: everything that is written together, up to the
    // next function. sin 2x is sin(2x), and sin x cos x is sin(x) cos(x).
    Reading read_bare_argument() {
        const bool minus = peek().kind == TokenKind::Minus;
        if (minus) {
            advance();
            if (too_many_operators()) return too_complicated();
        }
        Reading argument = read_expression(kExponent.right);
        while (argument && starts_factor() && next().meaning != Meaning::Builtin &&
               next().meaning != Meaning::Function) {
            if (too_many_operators()) return too_complicated();
            const Reading factor = read_expression(kExponent.right);
            if (!factor) return factor;
            argument = make(Kind::Multiply, {*argument, *factor});
        }
        if (!argument || !minus) return argument;
        return make(Kind::Negate, {*argument});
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
        std::optional<std::string> written = take_differential();
        in_integral_ = true;
        open_.push_back(advance().token.kind);
        std::vector<ExpressionPtr> parts;
        while (true) {
            const Reading part = read_expression(0);
            if (!part) {
                in_integral_ = false;
                return part;
            }
            parts.push_back(*part);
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
        if (const std::optional<std::string> after = take_differential_after()) {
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
            integrand = with_variable_as_parameter(integrand, *variable);
        }
        const ExpressionPtr& from = parts[parts.size() - 2];
        const ExpressionPtr& to = parts.back();
        if (has_parameter(*from) || has_parameter(*to)) {
            return wrong(std::format("The ends of an integral cannot use {}", parameter_));
        }
        return std::make_shared<const Expression>(
            Expression{.kind = Kind::Integral, .name = *variable, .parts = {integrand, from, to}});
    }

    // The dx or dt at the end of what is integrated, before the first comma: takes it out of the
    // pieces, and returns its letter. Nothing if there is none. The next piece is the (.
    std::optional<std::string> take_differential() {
        int depth = 0;
        std::size_t end = next_;  // the comma, or the ) of the integral
        for (; end < pieces_.size(); ++end) {
            const TokenKind kind = pieces_[end].token.kind;
            if (kind == TokenKind::Open) ++depth;
            if (kind == TokenKind::Close) --depth;
            if (kind == TokenKind::End || depth == 0 || (depth == 1 && kind == TokenKind::Comma)) {
                break;
            }
        }
        const std::size_t inside = next_ + 1;
        if (end <= inside || pieces_[end - 1].token.kind != TokenKind::Word) return std::nullopt;
        Piece& last = pieces_[end - 1];
        std::string letter;
        std::size_t first = end;  // the first piece to take out
        if (end - 1 > inside && pieces_[end - 2].token.kind == TokenKind::Word &&
            pieces_[end - 2].token.text == "d" && is_one_letter(last.token.text)) {
            letter = last.token.text;  // dx, cut into d and x; or d x
            first = end - 2;
        } else {
            // A word that could not be cut into names: dt, or tdt for t·dt.
            const std::string& text = last.token.text;
            std::size_t d = text.rfind('d');
            while (d != std::string::npos && !is_one_letter(std::string_view(text).substr(d + 1))) {
                d = d == 0 ? std::string::npos : text.rfind('d', d - 1);
            }
            if (d == std::string::npos) return std::nullopt;
            letter = text.substr(d + 1);
            if (d == 0) {
                first = end - 1;
            } else {  // what is before the d stays: x in xdt
                last.token.text = text.substr(0, d);
                last.meaning = last.token.text == parameter_                 ? Meaning::Parameter
                               : names_->variables.contains(last.token.text) ? Meaning::Variable
                                                                             : Meaning::Unknown;
            }
        }
        if (first > inside && first < end && pieces_[first - 1].token.kind == TokenKind::Times) {
            --first;  // x^2·dx
        }
        const auto at = [this](std::size_t k) {
            return pieces_.begin() + static_cast<std::ptrdiff_t>(k);
        };
        if (first == inside) {  // ∫(dx, 0, 1) is ∫(1 dx, 0, 1)
            Piece one{{TokenKind::Number, "1", 1}};
            one.token.from = one.token.to = pieces_[first].token.from;
            *at(first) = one;
            ++first;
        }
        pieces_.erase(at(first), at(end));
        return letter;
    }

    // The dx after the ) of an integral, as in ∫(x^2, 0, 1) dx: takes it out of the pieces, and
    // returns its letter. Nothing if there is none.
    std::optional<std::string> take_differential_after() {
        std::size_t end = next_;
        std::string word;
        while (end < pieces_.size() && pieces_[end].token.kind == TokenKind::Word &&
               pieces_[end].source == pieces_[next_].source) {
            word += pieces_[end].token.text;
            ++end;
        }
        // Not a name of the sheet, such as dx = 0.1; but d x, if d is one.
        const bool named = end == next_ + 1 && pieces_[next_].meaning != Meaning::Unknown;
        if (named || word.size() < 2 || word[0] != 'd' ||
            !is_one_letter(std::string_view(word).substr(1))) {
            return std::nullopt;
        }
        pieces_.erase(pieces_.begin() + static_cast<std::ptrdiff_t>(next_),
                      pieces_.begin() + static_cast<std::ptrdiff_t>(end));
        return word.substr(1);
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
                return wrong("' is only for functions, as in f'(2)");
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

    static std::unexpected<Problem> misplaced_comma() {
        return wrong("A comma only separates the values of a function");
    }

    // Counts one more operator. With too many, the tree would be too deep.
    bool too_many_operators() { return ++operators_ > expr::kMaxOperators; }
    static std::unexpected<Problem> too_complicated() {
        return wrong("This line is too complicated");
    }

    std::vector<Piece> pieces_;
    const Names* names_;
    std::string_view parameter_;
    bool in_integral_ = false;
    std::size_t next_ = 0;         // index of the next piece to read
    std::vector<TokenKind> open_;  // the ( and | that are not closed yet, the last one at the end
    std::size_t depth_ = 0;        // operands that are inside each other
    std::size_t operators_ = 0;
};

}  // namespace

const expr::BuiltinInfo* find_known_name(std::string_view name, bool any_case) {
    if (name == "π") return expr::find_builtin("pi");
    if (const expr::BuiltinInfo* builtin = expr::find_builtin(name)) {
        // √ is not a name here: the tokenizer knows it.
        return builtin->name == name ? builtin : nullptr;
    }
    return any_case && name.size() >= 2 ? expr::find_builtin_ignoring_case(name) : nullptr;
}

std::expected<ExpressionPtr, Problem> read_expression(std::span<const Token> tokens,
                                                      const Names& names,
                                                      std::string_view parameter) {
    return Parser(NameFinder(names, parameter).pieces_of(tokens), names, parameter).read();
}

}  // namespace calc::sheet
