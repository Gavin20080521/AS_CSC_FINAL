#pragma once

// Matrices, such as [2, 1; 1, -1], and what can be calculated with them (docs/07-mac-app.md,
// section 3, step 23). Only for the code of calc_sheet.

#include <cstddef>
#include <expected>
#include <string>

#include "calc/expr/trig.hpp"
#include "calc/sheet/evaluator.hpp"
#include "calc/sheet/expression.hpp"
#include "calc/sheet/lists.hpp"
#include "calc/sheet/problem.hpp"

namespace calc::sheet {

// The most numbers of a matrix, such as 20 rows of 20.
inline constexpr std::size_t kMostInMatrix = 400;

// Whether there is something in a prepared expression that without_matrices() has to calculate.
bool has_matrices(const Expression& prepared);

// The expression with A^T as the transposed matrix, if A is a matrix or a list, and not as a power:
// `values` has the values of all names but T.
ExpressionPtr with_transposed(const ExpressionPtr& e, const Values& values);

// What is left of an expression when its matrices were calculated.
struct WithoutMatrices {
    // The same with a number in the place of det(A) and A[1, 2], and a list in that of A [5, 1]: it
    // can still have lists in it (without_lists()). Null if the value is a matrix itself.
    ExpressionPtr expression{};
    GridPtr matrix{};
    std::string name{};  // "A", or "" if the matrix has no name
};
std::expected<WithoutMatrices, Problem> without_matrices(const ExpressionPtr& prepared,
                                                         const Values& values,
                                                         expr::AngleMode angle_mode,
                                                         const WithIntegrals& with_integrals);

// What to say where a single number is needed: "A is a matrix, but here …".
Problem not_a_number(const WithoutMatrices& found);

// Whether two matrices have the same numbers, as in A B = B A, or a matrix and a list, which can be
// a row or a column, or two lists. Different numbers can still have the same 10 digits: 1/3 and
// 0.3333333333. `left` and `right` are the two sides, prepared.
enum class Equality { Same, SameDigits, Different };
std::expected<Equality, Problem> compared(const ExpressionPtr& left, const ExpressionPtr& right,
                                          const Values& values, expr::AngleMode angle_mode,
                                          const WithIntegrals& with_integrals);

}  // namespace calc::sheet
