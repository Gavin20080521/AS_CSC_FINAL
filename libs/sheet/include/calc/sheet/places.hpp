#pragma once

#include <optional>
#include <vector>

#include "calc/expr/trig.hpp"
#include "calc/sheet/evaluator.hpp"

namespace calc::sheet {

// The places between `from` and `to` where the curve of `f` can have something too narrow to be
// seen in its values at 1000 places at equal distances: a spike, a corner, a pole or a step. In
// ascending order. `f` is an expression whose parameter is x.
//
// The formula says where they are. e^(-(10^6 (x - 0.3))^2) is a spike, because its exponent runs
// from -10^11 to 0 and back; and the spike is at 0.3, where x - 0.3, a part of the exponent, is 0.
// So the places are those where a part of such an exponent, of a denominator that comes near 0, of
// the g in |g|, √g or ln(g) and so on is 0, turns around (has a highest or lowest point), or begins
// to have a value. sin(x) + sin(3x)/3 has none: nothing in it can be narrow.
//
// Nothing if there are too many to look at each of them: more than 1000, as for |sin(x)| from 0 to
// 10000. Nor if there is a complex number in `f`.
std::optional<std::vector<double>> special_places(const Prepared& f, expr::AngleMode angle_mode,
                                                  double from, double to);

}  // namespace calc::sheet
