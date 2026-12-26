#pragma once

// Only for the files of this library.

#include <vector>

#include "calc/stats/fit.hpp"
#include "calc/stats/model.hpp"
#include "evaluation.hpp"

namespace calc::stats {

struct Exact {
    std::vector<Wide> unknowns{};
    double sum = 0;        // of the squares, over that of the squares of y
    bool settled = false;  // the last step changed nothing that matters: this is the lowest place
};

// Goes the last steps to the best values of the unknown numbers, from values that are close to
// them. The search stops when half of the digits are right, because next to the lowest place the
// sum of the squares changes so little.
Exact last_steps(const Model& model, const Samples& samples, const std::vector<double>& close);

}  // namespace calc::stats
