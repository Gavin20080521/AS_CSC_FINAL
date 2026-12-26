#pragma once

// Only for the files of this library.

#include <vector>

#include "calc/stats/fit.hpp"
#include "calc/stats/model.hpp"
#include "wide_functions.hpp"

namespace calc::stats {

// Some formulas are the same for other values of their numbers: -2 sin(-3 x) is 2 sin(3 x), and
// 2 sin(x + 7) is 2 sin(x + 0.717). Of those, this gives the ones that a person would write: b > 0
// and a > 0 in a sin(b x + c), and the c that is closest to 0.
std::vector<Wide> nicest(const Model& model, const Samples& samples, std::vector<Wide> unknowns);

}  // namespace calc::stats
