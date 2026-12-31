#pragma once

// The value of an expression whose numbers can be complex (step 23): of 2i + 1, and of √-4, which
// is 2i. The evaluator in evaluator.cpp is only for real numbers, and quick; it uses this one for
// an expression with an i in it. Only for the code of calc_sheet.

#include <optional>
#include <span>

#include "calc/expr/trig.hpp"
#include "calc/sheet/complex.hpp"
#include "calc/sheet/expression.hpp"
#include "complex_math.hpp"
#include "failure.hpp"

namespace calc::sheet {

// The first negative number whose square root was calculated, or its fourth root and so on: because
// of it, the value may not be real.
struct NegativeNumber {
    const Expression* part = nullptr;  // null if there is none
    double value = 0;
    // The call of the function that it is in, and the x of that; or null
    const Expression* function = nullptr;
    Complex x{};
};

struct ComplexOutcome {
    std::optional<RoundedComplex> value{};
    Failure failure{};  // why there is none
    NegativeNumber negative{};
};
// With `parameter` for x. Functions of a real number give what they give among real numbers:
// ln(-1) and asin(2) have no value, and (-8)^(1/3) is -2.
ComplexOutcome calculate_complex(const Expression& expression, expr::AngleMode angle_mode,
                                 const Complex& parameter = {}, std::span<const double> row = {});

// The expression, with their values in the place of the parts that have complex numbers in them but
// are always the same real number: 5 for the |w| of |w| x^2, where w is 3 + 4i. What is left can be
// an expression of real numbers, for which there is more: its zeros with all their digits, or a
// fit.
ExpressionPtr with_real_constants(const ExpressionPtr& expression, expr::AngleMode angle_mode);

}  // namespace calc::sheet
