#pragma once

// All roots of a polynomial, also those that are not real, and of one whose numbers are not real
// (step 23). Only for equation.cpp.

#include <optional>
#include <vector>

#include "calc/expr/wide.hpp"
#include "calc/sheet/complex.hpp"
#include "rational.hpp"

namespace calc::sheet {

// A number of a polynomial with 30 digits, and how far from the exact one it can be; and exactly,
// if it can be. The part that is multiplied with i is `im`.
struct ComplexCoefficient {
    expr::Wide re{};
    expr::Wide im{};
    double error = 0;
    std::optional<rational::Rational> exact_re{};
    std::optional<rational::Rational> exact_im{};
};

// The roots of the polynomial, each once, in no order. Number i of `p` belongs to z^i, and the last
// one is not 0. A part that is 0 but for rounding is 0, so a root is either real or not. Nothing if
// they cannot be calculated to at least 11 digits, as where the terms cancel too much, or where a
// root is there twice and the numbers are not exact.
std::optional<std::vector<Complex>> complex_roots(std::vector<ComplexCoefficient> p);

}  // namespace calc::sheet
