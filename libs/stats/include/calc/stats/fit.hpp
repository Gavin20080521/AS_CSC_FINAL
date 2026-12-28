#pragma once

#include <cstddef>
#include <expected>
#include <limits>
#include <vector>

#include "calc/stats/model.hpp"

namespace calc::stats {

// The points that a formula should go through: each has its inputs, such as an x, and a y.
struct Samples {
    std::vector<std::vector<double>> inputs{};  // a column for each input of the model
    std::vector<double> y{};
    // How far each y can be from what it should be, because numbers only have 16 digits. Empty if
    // the last digit of y is all that is rounded. The logarithm of a number next to 1 has fewer.
    std::vector<double> rounding{};
};

// More unknown numbers than this are not looked for.
inline constexpr std::size_t kMostUnknowns = 20;

// The formula that fits the samples best: the one with the smallest sum of the squares of the
// differences between its values and the y (least squares).
struct Fit {
    std::vector<double> unknowns{};  // the numbers that were found
    // Which part of the variation of y the formula does not explain: the sum of those squares, over
    // that of the squares of y - mean(y). R² is 1 less this. 0 only if the formula goes through all
    // samples, but for rounding; NaN if it does not and all y are the same.
    double unexplained = std::numeric_limits<double>::quiet_NaN();
};

struct NoFit {
    enum class Reason {
        // There are fewer samples with different inputs than unknown numbers
        TooFewSamples,
        // The formula has no value for one of the samples, whatever numbers were tried
        NoValue,
        // The formula has more unknown numbers than it needs: whatever the samples are, others for
        // those in `unknowns` give the same values, as those of R and C in e^(-t/(R C)) do
        TooManyUnknowns,
        // Other values of the numbers in `unknowns` fit these samples just as well: if all y are
        // the same, k can be anything in a e^(k x) + c
        Undetermined,
        // It fits better and better, the larger some numbers get: as a e^(k x) + c does if the
        // samples are on a straight line. So no values are the best.
        NoEnd,
        // One of the numbers is too large for a double
        OutOfRange
    };
    Reason reason = Reason::NoValue;
    std::vector<std::size_t> unknowns{};
};

// Finds the unknown numbers of a formula, without being told where to look for them. The same
// question always has the same answer.
std::expected<Fit, NoFit> fit(const Model& model, const Samples& samples);

}  // namespace calc::stats
