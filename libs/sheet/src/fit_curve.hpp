#pragma once

// Only for the files of this library.

#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "calc/expr/trig.hpp"
#include "calc/sheet/curve.hpp"
#include "calc/sheet/evaluator.hpp"
#include "calc/sheet/expression.hpp"
#include "fit_line.hpp"
#include "table_names.hpp"

namespace calc::sheet {

// The curve of a line that fits a formula to a table (fit_line.hpp): u + a t for v = u + a t, and
// √(k L) for T^2 = k L, which goes through the points of T.

struct FitCurve {
    // What the curve shows, for the first column of the table as the parameter. Null if there is
    // no curve; then `problem` says why.
    ExpressionPtr expression{};
    std::string problem{};
};

// `formulas` has the formula of each column that is calculated, and null for the others. `values`
// gives the lowest and the highest value of an expression at the points: T = -√(k L) has the same
// T^2.
FitCurve curve_of_fit(const FitLine& fit, const TableNames& table,
                      const std::vector<ExpressionPtr>& formulas,
                      const std::function<Range(const ExpressionPtr&)>& values);

// The expression with numbers in the place of its names, but not of those of `columns`, written as
// simply as a person would: "0.3 - 2t" for u + a t, and not "0.3 + -2t". Each number has at most so
// many `digits`. `value_of` gives the value of a part without columns, if it has one.
ExpressionPtr with_numbers(const ExpressionPtr& expression,
                           const std::function<std::optional<double>(const Expression&)>& value_of,
                           const ColumnPlaces& columns, int digits);
inline constexpr int kLabelDigits = 4;
inline constexpr int kShownDigits = 10;

}  // namespace calc::sheet
