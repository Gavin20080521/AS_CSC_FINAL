#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "calc/expr/builtins.hpp"
#include "calc/stats/distribution.hpp"

namespace calc::sheet {

enum class Kind {
    Number,     // 2.5
    Constant,   // pi or e
    Ans,        // the last result above the line
    Variable,   // a, whether a line such as a = 3 defines it or not
    Parameter,  // the x of f(x) = x^2 and of y = x^2, the t of s(t) = 4.9t^2
    Negate,
    Add,
    Subtract,
    Multiply,
    Divide,
    Power,
    Builtin,  // sqrt(2)
    Call,     // f(2), whether a line such as f(x) = x^2 defines it or not
    // (x^2)': the derivative of its part by the parameter, once for each ' in `name`. The sheet
    // puts what it is in its place before it calculates.
    Derivative,
    // ∫(x^2, 0, 1): the parts are what is integrated, and its two ends. A Parameter in the first
    // part is the x that the integral is over, whose name is `name` ("t" in ∫(4.9t^2, 0, 2)).
    Integral,
    // 5!, nCr(10, 3) and the functions of a TI-84 such as normalcdf(85, 115, 100, 15); and what is
    // asked about a random variable, whose name is `name`: P(85 < X < 115), with the two ends as
    // its parts, or E(X) (special.hpp).
    Special,
    // A column of a table, in the formula of another column: only after prepare() (evaluator.hpp),
    // with the index of the column as `value`.
    Column
};

struct SpecialFunction;
struct Expression;
using ExpressionPtr = std::shared_ptr<const Expression>;

// What a line calculates, as a tree. A tree never changes once it is made, so trees can share
// their parts.
struct Expression {
    Kind kind = Kind::Number;
    // Where it is in the text of its line, in bytes: from `from` up to `to`. Both are 0 for what
    // was calculated and not typed, such as the parts of a derivative.
    std::uint16_t from = 0;
    std::uint16_t to = 0;
    double value = 0;                            // Number and Constant; after prepare()
                                                 // (evaluator.hpp) also Variable and Ans
    std::string name{};                          // Variable, Parameter, Call and Integral:
                                                 // "radius". Derivative: "'" or "''" and so on.
                                                 // Number: its digits as they were
                                                 // typed, "2.50". Divide: "°" if it is an
                                                 // angle (degrees_in_radians())
    const expr::BuiltinInfo* builtin = nullptr;  // Constant and Builtin
    const SpecialFunction* special = nullptr;    // Special
    // P( ): whether its two ends count, as the 115 of P(85 < X ≤ 115) does. An end that is not
    // there is a Number with an infinite value.
    bool with_from = false;
    bool with_to = false;
    // The distribution of the random variable, whose numbers are behind the parts that were typed:
    // only after prepare().
    stats::DistributionKind distribution{};
    std::vector<ExpressionPtr> parts{};  // the operands, or the arguments
};

// 30° where angles are in radians (step 21): u·π/180, for the angle u. It is an ordinary product
// and quotient for whatever calculates with it, but degrees_of() can tell it from one that was
// typed.
ExpressionPtr degrees_in_radians(const ExpressionPtr& u);
// The u of such a u°, or null if the expression is something else.
const Expression* degrees_of(const Expression& expression);

// What an expression needs besides its own text. Each name is there once, in the order in which the
// text has them.
struct Uses {
    std::vector<std::string> variables{};
    std::vector<std::string> functions{};
    std::vector<std::string> randoms{};  // the X of P(X < 3)
    bool parameter = false;              // not the x of an integral, which is its own
    bool ans = false;
    bool integral = false;
};
Uses uses_of(const Expression& expression);

// The first place in the expression where the variable is, or null.
const Expression* find_variable(const Expression& expression, std::string_view name);

// The expression, with `change(part)` in the place of each of its first `count` parts. If that
// changes nothing, it is the same one.
template <class Change>
ExpressionPtr with_parts(const ExpressionPtr& e, std::size_t count, Change change) {
    std::optional<Expression> copy;
    for (std::size_t k = 0; k < count; ++k) {
        ExpressionPtr part = change(e->parts[k]);
        if (part == e->parts[k]) continue;
        if (!copy) copy = *e;
        copy->parts[k] = std::move(part);
    }
    return copy ? std::make_shared<const Expression>(std::move(*copy)) : e;
}

// "nCr(10, 3)" or "P(85 < X <= 115)", as it can be typed, with text_of() for each part.
std::string special_text(const Expression& special, std::string (*text_of)(const Expression&));

// Fully parenthesized text such as "((x ^ 3) - (a * x))". Tests use it to check how a line was
// read.
std::string to_text(const Expression& expression);

}  // namespace calc::sheet
