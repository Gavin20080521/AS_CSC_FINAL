#pragma once

// Only for the files of this library.

#include <cmath>
#include <cstddef>
#include <vector>

#include "calc/stats/fit.hpp"
#include "calc/stats/model.hpp"
#include "evaluation.hpp"
#include "orthogonal.hpp"

namespace calc::stats {

// A formula with the best values of its unknown numbers, for what can be said about them.
class Result {
  public:
    Result(const Model& model, const Samples& samples, std::vector<Wide> unknowns);

    const std::vector<Wide>& unknowns() const { return unknowns_; }

    // Whether the formula has a value for each sample. In a x^n, x^n can be too large for a double
    // although a is so small that both together are not.
    bool has_values() const { return std::isfinite(rest_); }

    // Whether the formula goes through all samples, but for the rounding of these to 16 digits. No
    // other numbers can be better then.
    bool is_exact() const { return rest_ <= rounding_; }

    // The same, but numbers that are not 0 only because the samples are rounded to 16 digits are 0.
    Result without_rounding() const;

    // Numbers that can be anything because the formula does not change with them here, as the k of
    // 0 e^(k x) + 5 can. None if there are no such numbers.
    std::vector<std::size_t> without_influence() const;

    // Numbers that can have other values although the formula fits just as well: the h and the c of
    // a |x - h| + c can if all samples are on one side of h. None if there are no such numbers.
    std::vector<std::size_t> undetermined() const;

    // Which part of the variation of y the formula does not explain: see Fit.
    double unexplained() const;

  private:
    void find_rounding();
    bool can_change(std::size_t unknown, const std::vector<double>& start) const;
    double rest_with(std::size_t unknown, double value, const std::vector<double>& start) const;
    bool is_as_good(double rest) const;

    const Model& model_;
    const Samples& samples_;
    std::vector<Wide> unknowns_;
    Orthogonal<Wide> slopes_;  // how the formula changes with each number
    double unit_ = 1;          // the length of y, for the lengths here, if that is not 0
    double rest_ = 0;          // the length of y less the formula
    double rounding_ = 0;      // how much of that can come from the samples, with 16 digits
};

}  // namespace calc::stats
