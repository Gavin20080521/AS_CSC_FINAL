#pragma once

#include <expected>
#include <span>

namespace calc::stats {

struct Sample {
    double x = 0;
    double y = 0;
};

// y = slope·x + intercept
struct FittedLine {
    double slope = 0;
    double intercept = 0;
};

enum class FitError {
    TooFewSamples,  // fewer than two
    NotFinite,      // an x or a y is infinite, or not a number
    SameX,          // all x are the same: the line would be vertical
    OutOfRange,  // the slope or the intercept is too large for a double, or the slope is not 0 but
                 // too small for one
};

// The line with the smallest sum of the squares of the distances to the samples, up and down (least
// squares). A sample that is there twice counts twice.
std::expected<FittedLine, FitError> linear_fit(std::span<const Sample> samples);

}  // namespace calc::stats
