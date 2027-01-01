#pragma once

#include <cstddef>
#include <expected>
#include <functional>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "calc/expr/builtins.hpp"
#include "calc/expr/trig.hpp"
#include "calc/sheet/expression.hpp"
#include "calc/sheet/problem.hpp"

namespace calc::sheet {

// How the Mac app reads what is typed: the way that people write mathematics (the rules are in
// docs/07-mac-app.md, section 3). The terminal program has a stricter reader of its own
// (calc/expr/parser.hpp).

enum class TokenKind {
    Number,
    Word,  // letters that belong together, with digits after them: radius, ax, v0
    Plus,
    Minus,
    Times,   // * × ·
    Divide,  // / ÷
    Caret,   // ^ and **, and what comes before the 2 of x²
    Root,    // √ and ∛
    Open,
    Close,
    Comma,
    Bar,    // | of |x|
    Prime,  // ' of f'(x)
    Equals,
    Tilde,         // ~, which fits a formula to a table, as in y ~ m x + b (step 22)
    Less,          // <, in a range such as 0 < x < 1 (step 20)
    LessEqual,     // <= ≤
    Greater,       // >
    GreaterEqual,  // >= ≥
    Integral,      // ∫ (step 20); the word int is one too
    Degree,        // the ° of 30° (step 21)
    Factorial,     // the ! of 5! (step 23)
    OpenBracket,   // [ and {, for a list such as [3, 5, 8] (step 23)
    CloseBracket,  // ] }
    Semicolon,     // ;, before the next row of a matrix, as in [2, 1; 1, -1]
    Dots,          // … and ..., as in [1, ..., 10]
    Unknown,       // a sign without a meaning, such as #: only from all_tokens()
    End
};

// < ≤ > ≥
bool is_comparison(TokenKind kind);

// ( and [, and what closes them. A comma inside them does not divide what is around them.
constexpr bool opens(TokenKind kind) {
    return kind == TokenKind::Open || kind == TokenKind::OpenBracket;
}
constexpr bool closes(TokenKind kind) {
    return kind == TokenKind::Close || kind == TokenKind::CloseBracket;
}

struct Token {
    TokenKind kind = TokenKind::End;
    // Number: its digits, "2.5e-3". Word: its letters. Root: "sqrt" or "cbrt". Unknown: the sign.
    // Equals: the = right before it, if there is one.
    // The many ways to write the same character are one here: （ is (, ２ is 2.
    std::string text{};
    double value = 0;  // Number
    // Where it is in the line, in bytes: from `from` up to `to`. The app changes the ends of an
    // integral there when they are dragged on the graph.
    std::size_t from = 0;
    std::size_t to = 0;
    bool space = false;  // whether there is a space before it
};

struct Tokens {
    std::vector<Token> tokens{};       // the last one is always End
    std::optional<Problem> problem{};  // if there is one, the tokens are those before it
};
Tokens tokenize(std::string_view line);

// All the tokens of a line, also those after a problem: for showing a line that is wrong. A new
// name begins at each of `cuts`, in bytes, without a space before it: with a cut at 1, asin is a
// and sin.
std::vector<Token> all_tokens(std::string_view line, std::span<const std::size_t> cuts = {});

// What the sheet around a line says about what is in it: the names that its lines define, and what
// 30° is, 30 in degrees and π/6 in radians.
struct Names {
    std::set<std::string, std::less<>> variables{};
    std::set<std::string, std::less<>> functions{};
    std::set<std::string, std::less<>> randoms{};  // the X of X ~ N(100, 15)
    // Those of the columns of all tables. A formula can use them only as lists, as in mean(v).
    std::set<std::string, std::less<>> columns{};
    // Whether a line such as y = x^2 says what y is in y', y(2) and ∫(y, 0, 1).
    bool y = false;
    // Whether i is the imaginary unit, if no line and no column is called i.
    bool imaginary = true;
    expr::AngleMode angle_mode = expr::AngleMode::Radians;
};

// The constant or function that every sheet knows by this name, or nullptr: pi, π, sin, arcsin,
// which is asin, and lg, which is log. With `any_case`, also for names of two letters or more in
// other upper and lower case, such as Sin.
const expr::BuiltinInfo* find_known_name(std::string_view name, bool any_case = false);

// Reads an expression. `tokens` is all of it, and ends with End. `parameter` is the name that
// stands for the number on the x axis or the argument of a function: "x", or "t" for s(t) = 4.9t^2.
// A name that is not in `names` is not a problem here: it becomes a Variable, or a Call if a (
// follows it. The y of y' becomes a Call of kCurveOfY (names.hpp).
std::expected<ExpressionPtr, Problem> read_expression(std::span<const Token> tokens,
                                                      const Names& names,
                                                      std::string_view parameter = "x");

// The random variable that every sheet knows: N(0, 1), unless a line defines Z.
inline constexpr std::string_view kStandardNormal = "Z";

// The first = or ~ of a line, which divides it into two sides, or the index of End. Not the = of
// P(X = 3).
std::size_t first_sign(std::span<const Token> tokens, TokenKind kind);

// What to say to a number with a comma, such as 1,000 or 2,5: `comma` is the index of the first one
// in `tokens`. Nothing if there is no number right before it and right behind it.
std::optional<Problem> number_with_comma(std::span<const Token> tokens, std::size_t comma);

}  // namespace calc::sheet
