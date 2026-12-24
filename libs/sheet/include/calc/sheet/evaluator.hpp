#pragma once

#include <cstddef>
#include <expected>
#include <map>
#include <string>

#include "calc/expr/trig.hpp"
#include "calc/sheet/expression.hpp"

namespace calc::sheet {

// An expression that can be calculated without looking up names: its variables and Ans have their
// values, and each Call has the expression of its function as a second part.
struct Prepared {
    ExpressionPtr expression{};
    std::size_t steps = 0;  // the parts to calculate for one value, with those of functions
    std::size_t depth = 0;  // the parts that are inside each other
};

// The most steps for one value. Functions can use each other, so without a limit a few short lines
// could run for years: with f(x) = x+x, g(x) = f(x)+f(x), h(x) = g(x)+g(x) and so on, each line
// doubles the work. A graph needs thousands of values for every picture.
inline constexpr std::size_t kMaxSteps = 5000;

// Calculating is recursive, so too many parts inside each other could overflow the stack.
inline constexpr std::size_t kMaxDepth = 1000;

// What the names of a sheet stand for.
struct Values {
    std::map<std::string, double, std::less<>> variables{};
    std::map<std::string, Prepared, std::less<>> functions{};
    double ans = 0;
};

// Fills in `values`, which must have all the names that the expression uses. The result can be
// calculated only if it is not above the two limits.
Prepared prepare(const Expression& expression, const Values& values);

// The steps and depth of an expression that is prepared already, such as a derivative made from a
// prepared expression (derivative.hpp).
Prepared measure(const ExpressionPtr& expression);

// The value with `parameter` for x, always a finite number and never -0; or why there is none, as
// a message for the user.
std::expected<double, std::string> evaluate(const Prepared& prepared, expr::AngleMode angle_mode,
                                            double parameter = 0);

// Whether there is no value because a number on the way is too large for a double, as x^-2 is in
// ln(x^-2) at 10^-200.
bool is_too_large(const Prepared& prepared, expr::AngleMode angle_mode, double parameter);

}  // namespace calc::sheet
