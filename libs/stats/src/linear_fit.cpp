#include "calc/stats/linear_fit.hpp"

#include <algorithm>
#include <cmath>
#include <numeric>

namespace calc::stats {
namespace {

// Moves the numbers from `low` to `high` to numbers from -2 to 2 around 0. Subtracting the center
// first keeps numbers next to each other apart, such as years; and nothing gets too large.
class Axis {
  public:
    Axis(double low, double high) : center_(std::midpoint(low, high)) {
        const double radius = std::max(high - center_, center_ - low);
        exponent_ = radius == 0 ? 0 : std::ilogb(radius);
    }

    double operator()(double value) const { return std::scalbn(value - center_, -exponent_); }
    double center() const { return center_; }
    int exponent() const { return exponent_; }

  private:
    double center_;
    int exponent_ = 0;
};

// A sum that also adds up what each addition rounds away (Neumaier's method).
class Sum {
  public:
    void add(double term) {
        const double next = total_ + term;
        rounded_ +=
            std::fabs(total_) >= std::fabs(term) ? (total_ - next) + term : (term - next) + total_;
        total_ = next;
    }

    double value() const { return total_ + rounded_; }

  private:
    double total_ = 0;
    double rounded_ = 0;
};

}  // namespace

// QR decomposition of the matrix with the columns 1 and x, not the normal equations, which would
// lose twice as many digits (docs/01-requirements.md). The first column of Q is constant, so
// projecting on it is taking the mean; the second is (x - mean) / size.
std::expected<FittedLine, FitError> linear_fit(std::span<const Sample> samples) {
    if (samples.size() < 2) return std::unexpected(FitError::TooFewSamples);
    Sample low = samples.front();
    Sample high = low;
    for (const Sample& sample : samples) {
        if (!std::isfinite(sample.x) || !std::isfinite(sample.y)) {
            return std::unexpected(FitError::NotFinite);
        }
        low = {.x = std::min(low.x, sample.x), .y = std::min(low.y, sample.y)};
        high = {.x = std::max(high.x, sample.x), .y = std::max(high.y, sample.y)};
    }
    if (low.x == high.x) return std::unexpected(FitError::SameX);
    if (low.y == high.y) return FittedLine{.slope = 0, .intercept = low.y};

    const Axis x(low.x, high.x);
    const Axis y(low.y, high.y);
    const auto count = static_cast<double>(samples.size());
    Sum sum_x;
    Sum sum_y;
    for (const Sample& sample : samples) {
        sum_x.add(x(sample.x));
        sum_y.add(y(sample.y));
    }
    const double mean_x = sum_x.value() / count;
    const double mean_y = sum_y.value() / count;
    Sum squares;
    for (const Sample& sample : samples) {
        const double dx = x(sample.x) - mean_x;
        squares.add(dx * dx);
    }
    const double size = std::sqrt(squares.value());  // not 0: two x are different

    // The slope that is left in the samples when a line with the slope `known` is taken away.
    const auto slope_left = [&](double known) {
        Sum sum;
        for (const Sample& sample : samples) {
            const double dx = x(sample.x) - mean_x;
            const double q = dx / size;
            const double rest = std::fma(-known, dx, y(sample.y) - mean_y);
            sum.add(q * rest);
            sum.add(std::fma(q, rest, -(q * rest)));  // what the product rounds away
        }
        return sum.value() / size;
    };
    const double first = slope_left(0);
    const double scaled_slope = first + slope_left(first);  // the second time for the last digits

    // Back to the units of the samples
    const double slope = std::scalbn(scaled_slope, y.exponent() - x.exponent());
    if (!std::isfinite(slope) || (scaled_slope != 0 && slope == 0)) {
        return std::unexpected(FitError::OutOfRange);
    }
    const double offset = std::fma(-scaled_slope, mean_x, mean_y);
    double intercept = std::fma(-slope, x.center(), y.center()) + std::scalbn(offset, y.exponent());
    if (!std::isfinite(intercept)) {
        // The two parts can be too large and their sum not: a quarter of each is not too large.
        const double quarter = std::fma(-slope, x.center() / 4, y.center() / 4);
        intercept = 4 * (quarter + std::scalbn(offset, y.exponent() - 2));
    }
    if (!std::isfinite(intercept)) return std::unexpected(FitError::OutOfRange);
    return FittedLine{.slope = slope, .intercept = intercept};
}

}  // namespace calc::stats
