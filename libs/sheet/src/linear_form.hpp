#pragma once

// Expressions such as 2x + y - 5, in which each unknown is only to the first power (step 23): the
// sides of the equations of a system, and without an unknown the numbers of a matrix. Only for the
// code of calc_sheet.

#include <cstddef>
#include <expected>
#include <optional>
#include <vector>

#include "calc/expr/trig.hpp"
#include "calc/sheet/expression.hpp"
#include "calc/sheet/problem.hpp"
#include "quantity.hpp"

namespace calc::sheet {

// constant + factors[0]·x + factors[1]·y + …, for the unknowns x, y and so on
struct LinearForm {
    Quantity constant{};
    std::vector<Quantity> factors{};  // as many as there are unknowns, or none if all are 0

    bool is_constant() const { return factors.empty(); }
};

// Why an expression is no such form.
struct NotLinear {
    // A number in it has no value, as 1/0; or else the message is empty.
    Problem problem{};
    // The part of the expression that is not linear: x^2, 1/x, sin(x), or the product x y.
    const Expression* part = nullptr;
};

// The form of a prepared expression (evaluator.hpp), where a Column stands for each unknown, with
// its index as `value`; `x` is the index of the one that is the parameter, if there is one. Numbers
// are exact where they can be: 0.1 is 1/10.
std::expected<LinearForm, NotLinear> linear_form(const ExpressionPtr& prepared,
                                                 std::size_t unknowns, expr::AngleMode angle_mode,
                                                 std::optional<std::size_t> x = {});

}  // namespace calc::sheet
