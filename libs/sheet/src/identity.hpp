#pragma once

// Only for the files of this library.

#include "calc/expr/trig.hpp"
#include "zeros_beside.hpp"

namespace calc::sheet {

// Where an equation is true: at single x or nowhere, for every x (where both sides have a value),
// as sin(x)^2 + cos(x)^2 = 1 is, or for all x along a piece, as |x| = x is for x ≥ 0.
enum class Truth { AtSingleX, Everywhere, AlongAPiece };

// For x between `from` and `to`, which can be infinite. Between two of the `places`, which are the
// corners, poles and ends of the curves, the difference of the sides is smooth: it is 0 all the way
// from one place to the next, or only at single x. So a few x between them can tell, with 30
// digits.
//
// Values at equal distances cannot: from -10 to 10, √(x - 10) = 0 has one, where it is true, and
// x sin(100πx) is 0 at each multiple of 0.01.
Truth truth_of(const Sides& sides, expr::AngleMode angle_mode, const Places& places, double from,
               double to);

}  // namespace calc::sheet
