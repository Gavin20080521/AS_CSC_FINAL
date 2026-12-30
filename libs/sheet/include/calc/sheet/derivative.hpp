#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>

#include "calc/expr/trig.hpp"
#include "calc/sheet/evaluator.hpp"
#include "calc/sheet/expression.hpp"

namespace calc::sheet {

// f' is the derivative of f, and f'' that of f'. The name of a function never has a ' itself.
struct DerivativeName {
    std::string_view function;  // "f" for f''
    std::size_t order = 0;      // the number of ', 0 for f itself
};
DerivativeName split_derivative_name(std::string_view name);

// f''''''''' (9 of them) is as far as a sheet goes: each ' can make the expression longer.
inline constexpr std::size_t kMaxDerivativeOrder = 9;

// The derivative of `expression` by its parameter (the x of f(x) = x^3 - a x), found with the
// rules of differentiation and written as simply as a textbook would: 3x^2 - a. Names such as a
// are constants. It works on both kinds of trees:
// - as read, with names: a call f(u) gives f'(u)·u', the chain rule, and the sheet defines f'.
//   `values` says which names are lists.
// - prepared (evaluator.hpp): each call carries the expression of its function, and so does the
//   call of f' that replaces it, so the result can be calculated as it is.
// In degrees, sin(x) is the sine of πx/180, so its derivative is π/180·cos(x).
// Nothing if the result would have more than `max_parts` parts.
std::optional<ExpressionPtr> derivative(const ExpressionPtr& expression, expr::AngleMode angle_mode,
                                        const Values* values = nullptr,
                                        std::size_t max_parts = 100000);

// The derivative of a prepared expression, to calculate with: it has no value where the function
// has none. The rules alone give 1/x for ln(x), which has values for x < 0 too, and 0 for x/x, even
// at 0. So 0·ln(x) is added for each such part of the function that is not in the result anyway.
std::optional<ExpressionPtr> derivative_in_domain(const ExpressionPtr& expression,
                                                  expr::AngleMode angle_mode);

// Whether there is a ' in an expression: (x^2)', or in the result of derivative() what has none.
bool has_derivative(const Expression& expression);

// The expression with each parameter called `parameter`: f'(x) shows the derivative of
// s(t) = 4.9t^2 as 9.8x.
ExpressionPtr with_parameter(const ExpressionPtr& expression, std::string_view parameter);

// The expression as it could be typed again: "3x^2 - a", "a cos(a x)", "-1/x^2".
std::string input_text(const Expression& expression);

}  // namespace calc::sheet
