#pragma once

// Only for the files of this library.

#include <cstddef>
#include <map>
#include <optional>
#include <vector>

#include "calc/stats/model.hpp"
#include "evaluation.hpp"

namespace calc::stats {

// Whether the formula is a sum of numbers times the unknown numbers of a set, as m x + b is for m
// and b together. Then the best values of them can be calculated, and need not be looked for.
bool is_linear(const Model& model, Unknowns set);

// A model with other unknown numbers that say the same, but are easier to find. With years for x,
// the a of 1 + a e^(-k x) is 10^30, and each small step of k changes it by a factor of 10. In
// 1 + a' e^(-k (x - x0)), where x0 is in the middle of the samples, both stay small. In the same
// way b x + c becomes b (x - x0) + c'.
class Centered {
  public:
    // The numbers of `linear` need no such help. `middle` has the inputs of the sample in the
    // middle.
    Centered(const Model& model, Unknowns linear, std::vector<double> middle);

    const Model& model() const { return model_; }

    // An unknown number that is added to something with an input, as c' is above. That is the step
    // `other`, which is 0 in the middle of the samples.
    struct Offset {
        std::size_t unknown = 0;
        std::size_t other = 0;
        // Together they are 0 if the unknown number is this times the value of the other step: 1
        // for x - h, and -1 for x + b.
        double zero = 1;
    };
    const std::vector<Offset>& offsets() const { return offsets_; }

    // The unknown numbers of the first model, for those that were found for model().
    std::vector<Wide> restored(const std::vector<Wide>& found) const;

  private:
    // e^(k x), b^x or x^n, divided by what it is in the middle of the samples, and that number.
    struct Growth {
        std::size_t step = 0;
        std::size_t in_middle = 0;
    };
    std::optional<Growth> growth_of(std::size_t step);
    std::size_t in_middle(std::size_t step);
    bool has_input(std::size_t step) { return in_middle(step) != step; }

    std::vector<double> middle_;
    Model model_;
    std::map<std::size_t, std::size_t> in_middle_;
    std::vector<Offset> offsets_;
    // How to get the first number: `operation` with the new one and the value of a step.
    struct Way {
        std::size_t unknown = 0;
        Operation operation = Operation::Add;
        std::size_t step = 0;
    };
    std::vector<Way> ways_;
};

}  // namespace calc::stats
