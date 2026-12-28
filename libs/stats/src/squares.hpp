#pragma once

// Only for the files of this library.

#include <cstddef>
#include <limits>
#include <vector>

#include "calc/stats/fit.hpp"
#include "calc/stats/model.hpp"
#include "evaluation.hpp"

namespace calc::stats {

// How well a formula fits samples, for given values of its unknown numbers. Some of them, such as
// the a and the c of a e^(k x) + c, are linear together. They always get the values that are best
// for the others, so that only the others, here k, have to be looked for (variable projection).
class Squares {
  public:
    struct Place {
        std::vector<double> unknowns{};
        // The sum of the squares of y less the formula, over that of the squares of y. Infinite if
        // the formula has no value for a sample, or if its parts are so much larger than y that
        // rounding decides what is left when they cancel each other.
        double sum = std::numeric_limits<double>::infinity();
        std::vector<double> rest{};  // y less the formula for each sample
        // Only from with_slopes(): how the formula changes with each of the others, less what the
        // linear numbers can make up for. There are fewer if one of them is infinite.
        std::vector<std::vector<double>> slopes{};
    };

    Squares(const Model& model, const Samples& samples);

    // Which numbers are linear together, and the others
    const std::vector<std::size_t>& linear() const { return linear_; }
    const std::vector<std::size_t>& others() const { return others_; }

    // `unknowns` has values for the others. Those for the linear ones do not matter. at() is the
    // fast one of the two: it sees less of what rounding does.
    Place at(std::vector<double> unknowns) { return place(std::move(unknowns), false); }
    Place with_slopes(std::vector<double> unknowns) { return place(std::move(unknowns), true); }

    // Goes downhill from a place, in at most so many steps (Levenberg and Marquardt).
    struct Improved {
        Place place{};
        bool settled = false;  // there is no better one next to it
    };
    Improved improve(const std::vector<double>& unknowns, int steps);

    // The sum if the formula is 0
    double nothing() const { return length_of_y_ > 0 ? 1 : 0; }

    // The values of a step of the model at the last place
    std::vector<double> values(std::size_t step) const { return evaluation_.values(step); }

  private:
    Place place(std::vector<double> unknowns, bool with_slopes);

    std::vector<std::size_t> linear_;
    std::vector<std::size_t> others_;
    Unknowns linear_set_ = 0;
    Unknowns others_set_ = 0;
    std::vector<double> y_;
    double length_of_y_ = 0;
    double size_of_y_ = 1;  // the same, if that is not 0
    Evaluation<double> evaluation_;
};

// What is added up in a formula may be this many times as large as y, so that half of the 16 digits
// are left when it cancels.
inline constexpr double kMostCancelled = 1e8;

// As many numbers of a model as possible that are linear together
Unknowns linear_unknowns(const Model& model);

}  // namespace calc::stats
