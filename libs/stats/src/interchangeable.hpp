#pragma once

// Only for the files of this library.

#include <cstddef>
#include <vector>

#include "calc/stats/fit.hpp"
#include "calc/stats/model.hpp"
#include "centered.hpp"

namespace calc::stats {

// The numbers of which a formula has more than it needs, whatever y is: R and C in e^(-t/(R C)),
// where only R C matters, or a, b and c in a sqrt(b x + c). None if there are no such numbers.
// `centered` is the same formula with other numbers, and `found` has those that were found.
std::vector<std::size_t> interchangeable(const Model& model, const Centered& centered,
                                         const Samples& samples, const std::vector<Wide>& found);

}  // namespace calc::stats
