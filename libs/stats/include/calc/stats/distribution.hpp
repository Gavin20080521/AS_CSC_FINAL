#pragma once

#include <cstddef>
#include <expected>
#include <functional>
#include <limits>
#include <optional>

namespace calc::stats {

// The distributions of step 23 of the Mac app (docs/07-mac-app.md, section 3), and their one or two
// numbers.
enum class DistributionKind {
    Normal,       // the mean, and the standard deviation
    Binomial,     // how many tries, and the probability p that one succeeds
    Geometric,    // p; X is the number of the first try that succeeds: 1, 2, 3 and so on
    Poisson,      // the mean
    Student,      // t: the degrees of freedom
    ChiSquared,   // the degrees of freedom
    Fisher,       // F: the degrees of freedom above and below
    Uniform,      // the smallest and the largest number
    Exponential,  // the rate, which is 1 divided by the mean
};

std::size_t count_of_numbers(DistributionKind kind);  // 1 or 2

// Whether X is always a whole number. The graph has bars then, and not a curve.
bool is_discrete(DistributionKind kind);

struct Distribution {
    DistributionKind kind = DistributionKind::Normal;
    double first = 0;
    double second = 1;  // not used by those with one number

    bool operator==(const Distribution&) const = default;
};

// The most tries of a binomial distribution. Larger numbers would take too long to calculate; that
// goes for the first number of Poisson, χ² and F too.
inline constexpr double kLargest = 1e9;

// The distribution with these numbers. If one of them cannot be, this says which one: 0 for the
// first, as for 2.5 tries, or 1 for the second, as for a standard deviation of -2.
std::expected<Distribution, std::size_t> make_distribution(DistributionKind kind, double first,
                                                           double second = 1);

// Two probabilities that are 1 together. Each has all of its digits: P(X > 37) of N(0, 1) is
// 5.7 × 10^-300, which 1 - P(X ≤ 37) cannot tell from 0.
struct Parts {
    double inside = 0;   // that what is asked for happens
    double outside = 1;  // that it does not
};

// P(X ≤ x)
Parts up_to(const Distribution& distribution, double x);

// Which X count, as in P(85 < X ≤ 115). Whether the ends are among them only matters if X is
// always a whole number.
struct Range {
    double from = -std::numeric_limits<double>::infinity();
    double to = std::numeric_limits<double>::infinity();
    bool with_from = true;
    bool with_to = true;
};
Parts probability(const Distribution& distribution, const Range& range);

// P(X = x) if X is always a whole number, or else how high the curve is at x. Infinite at 0 for
// some, such as χ² with 1 degree of freedom.
double density(const Distribution& distribution, double x);

// Nothing if there is none, or if it is infinite: t with 1 degree of freedom has no mean.
std::optional<double> mean(const Distribution& distribution);
std::optional<double> variance(const Distribution& distribution);

// The x with P(X ≤ x) = p, or if X is always a whole number, the smallest one with P(X ≤ x) ≥ p.
// `rest` is 1 - p, for a p so close to 1 that a double has lost its digits. Infinite for 0 and 1 if
// X can be any number.
double quantile(const Distribution& distribution, double p, double rest);

// What a graph should show: x from `from` to `to`, where nearly all of X is, and y up to `top`.
struct View {
    double from = 0;
    double to = 1;
    double top = 1;
};
View good_view(const Distribution& distribution);

// The place between a and b where f goes through 0: f(a) and f(b) have different signs, or one of
// them is 0. As close as doubles can say (R. P. Brent's method).
double crossing(const std::function<double(double)>& f, double a, double b);

}  // namespace calc::stats
