#pragma once

#include "calc/expr/trig.hpp"
#include "calc/sheet/evaluator.hpp"

namespace calc::sheet {

// Whether left = right can be true for an x from `from` to `to`. False only if it cannot be,
// however fast a curve goes up and down there: for sin(x^2) = 10 it is false everywhere, and for
// cos(x^2) = 2x from 1 to 1000. True does not say that there is a solution.
//
// This is interval arithmetic: for each part of the formula, two numbers that all its values lie
// between, from those of the parts inside it. sin(…) lies between -1 and 1, so sin(…) - 10 lies
// between -11 and -9. They can be farther apart than the values really are: in x - x, the two x
// count as different numbers.
bool can_be_equal(const Prepared& left, const Prepared& right, expr::AngleMode angle_mode,
                  double from, double to);

// Whether the curve of f surely has no pole and no gap from `from` to `to`, as those of tan(x) and
// √x have at π/2 and below 0. Then it goes through 0 between two x where its values have different
// signs. False if that is not sure.
bool has_no_gap(const Prepared& f, expr::AngleMode angle_mode, double from, double to);

}  // namespace calc::sheet
