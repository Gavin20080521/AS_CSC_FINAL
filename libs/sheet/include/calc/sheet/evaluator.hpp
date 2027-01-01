#pragma once

#include <cstddef>
#include <expected>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "calc/expr/trig.hpp"
#include "calc/sheet/complex.hpp"
#include "calc/sheet/expression.hpp"
#include "calc/sheet/problem.hpp"
#include "calc/stats/distribution.hpp"

namespace calc::sheet {

// An expression that can be calculated without looking up names: its variables and Ans have their
// values, and each Call has the expression of its function as a second part.
struct Prepared {
    ExpressionPtr expression{};
    std::size_t steps = 0;  // the parts to calculate for one value, with those of functions
    std::size_t depth = 0;  // the parts that are inside each other
    bool complex = false;   // whether there is an i in it, or a name whose value has one
};

// The most steps for one value. Functions can use each other, so without a limit a few short lines
// could run for years: with f(x) = x+x, g(x) = f(x)+f(x), h(x) = g(x)+g(x) and so on, each line
// doubles the work. A graph needs thousands of values for every picture.
inline constexpr std::size_t kMaxSteps = 5000;

// Calculating is recursive, so too many parts inside each other could overflow the stack.
inline constexpr std::size_t kMaxDepth = 1000;

// The X of X ~ N(100, 15).
struct RandomVariable {
    stats::DistributionKind kind{};
    std::vector<Prepared> numbers{};  // as many as the distribution has
};

// The numbers of a list (step 23). Where a table has a row without a number, it is NaN.
struct ListValues {
    std::vector<double> numbers{};
    // The table whose rows these are, if they come only from its columns: then those of two lists
    // belong together also if one has a number less.
    std::optional<std::size_t> table{};
};
using ListPtr = std::shared_ptr<const ListValues>;

// The numbers of a matrix (step 23), as fractions where they can be.
struct Grid;  // elimination.hpp
using GridPtr = std::shared_ptr<const Grid>;

// What the names of a sheet stand for.
struct Values {
    std::map<std::string, double, std::less<>> variables{};
    std::map<std::string, ListPtr, std::less<>> lists{};  // variables too, and kAns
    std::map<ColumnCode, ListPtr> columns{};
    std::map<std::string, GridPtr, std::less<>> matrices{};  // variables too, and kAns
    // Those that are not real numbers: variables too, and kAns
    std::map<std::string, Complex, std::less<>> complex{};
    std::map<std::string, Prepared, std::less<>> functions{};
    std::map<std::string, RandomVariable, std::less<>> randoms{};
    double ans = 0;  // if none of the others has one with the name kAns
};
inline constexpr std::string_view kAns = "Ans";

// The columns of a table (table.hpp) by their names: the index of each.
using ColumnPlaces = std::map<std::string, std::size_t, std::less<>>;

// Fills in `values`, which must have all the names that the expression uses, except those of
// `columns`: these get a value for each row of a table only when it is calculated. The result can
// be calculated only if it is not above the two limits, and after without_matrices() (matrices.hpp)
// and without_lists() (lists.hpp) if there are matrices or lists in it.
Prepared prepare(const Expression& expression, const Values& values,
                 const ColumnPlaces& columns = {});

// The steps and depth of an expression that is prepared already, such as a derivative made from a
// prepared expression (derivative.hpp).
Prepared measure(const ExpressionPtr& expression);

// The number that the row has for a Column. Nothing if it has none, as where one part of an
// expression is calculated alone, to see whether it has a value at all.
std::optional<double> number_in_row(const Expression& column, std::span<const double> row);

// The value with `parameter` for x, always a finite number and never -0. Nothing if there is none,
// or if it is not a real number, as i + 1; but |3 + 4i| is 5.
// `row` has a number for each column of the table that the expression belongs to.
std::optional<double> evaluate(const Prepared& prepared, expr::AngleMode angle_mode,
                               double parameter = 0, std::span<const double> row = {});

// Why evaluate() gives nothing: "Division by zero, because x − 3 is 0", and the part of the line
// that is 0. For an expression that has a value, the problem is empty.
Problem why_no_value(const Prepared& prepared, expr::AngleMode angle_mode, double parameter = 0,
                     std::span<const double> row = {});

// The same for an expression that has no value for any x, because a part without x has none, as
// the 1/0 of x + 1/0. Nothing if there is no such part.
std::optional<Problem> why_never_a_value(const Prepared& prepared, expr::AngleMode angle_mode);

// The value where it can be any complex number, as that of 2i + 1. And of √-4, which is 2i: in a
// line, but not in a curve, a square root of a negative number is one too.
struct ComplexValue {
    Complex value{};
    // Which number is negative, if there is an even root of one: "−4 is negative", or "b^2 − 4a c
    // is −16". Or empty.
    std::string because{};
};
std::expected<ComplexValue, Problem> evaluate_complex(const Prepared& prepared,
                                                      expr::AngleMode angle_mode,
                                                      const Complex& parameter = {});

// Whether the curve of the expression is nowhere, as that of x + 2i, because its values are no real
// numbers. If some are, or if it has no values at all, this is false. `row` is as in evaluate().
bool is_never_real(const Prepared& prepared, expr::AngleMode angle_mode,
                   std::span<const double> row = {});

// Whether there is no value because a number on the way is too large for a double, as x^-2 is in
// ln(x^-2) at 10^-200.
bool is_too_large(const Prepared& prepared, expr::AngleMode angle_mode, double parameter);

}  // namespace calc::sheet
