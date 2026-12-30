#include "calc/stats/distribution.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <utility>

#include "gamma_beta.hpp"

namespace calc::stats {
namespace {

using enum DistributionKind;

constexpr double kInfinity = std::numeric_limits<double>::infinity();

Parts swapped(Parts parts) { return {parts.outside, parts.inside}; }

// A whole number, but for rounding: 0.1 · 3 · 10 is 3.
double without_rounding(double x) {
    const double whole = std::round(x);
    return std::fabs(x - whole) <= 1e-12 * std::max(1.0, std::fabs(x)) ? whole : x;
}
bool is_whole(double x) { return std::trunc(x) == x; }

// The numbers that X can be.
double smallest(const Distribution& d) {
    switch (d.kind) {
        case Normal:
        case Student:
            return -kInfinity;
        case Geometric:
            return 1;
        case Uniform:
            return d.first;
        default:
            return 0;
    }
}
double largest(const Distribution& d) {
    if (d.kind == Uniform) return d.second;
    return d.kind == Binomial ? d.first : kInfinity;
}

// ---- P(X ≤ x) ----

Parts normal(double z) {
    return {std::erfc(-z / std::numbers::sqrt2) / 2, std::erfc(z / std::numbers::sqrt2) / 2};
}

Parts student(double t, double freedom) {
    const double square = t * t;
    if (std::isinf(square)) return t < 0 ? Parts{0, 1} : Parts{1, 0};
    const double sum = freedom + square;
    const Parts farther = beta_parts(freedom / 2, 0.5, freedom / sum, square / sum);  // on 2 sides
    const Parts below{farther.inside / 2, 0.5 + farther.outside / 2};
    return t < 0 ? below : swapped(below);
}

Parts fisher(double f, double above, double below) {
    const double ratio = above / below * f;
    if (std::isinf(ratio)) return {1, 0};
    return beta_parts(above / 2, below / 2, ratio / (1 + ratio), 1 / (1 + ratio));
}

// 1 - e^-x, and e^-x
Parts exponential(double x) { return {-std::expm1(-x), std::exp(-x)}; }

// The sum of the curve from a to b, which is a short way, by the rule of Gauss and Legendre.
double short_integral(const Distribution& d, double a, double b) {
    constexpr double kPlaces[] = {0.1488743389816312, 0.4333953941292472, 0.6794095682990244,
                                  0.8650633666889845, 0.9739065285171717};
    constexpr double kWeights[] = {0.2955242247147529, 0.2692667193099963, 0.2190863625159820,
                                   0.1494513491505806, 0.0666713443086881};
    const double middle = a + (b - a) / 2;
    const double half = (b - a) / 2;
    double sum = 0;
    for (std::size_t i = 0; i < std::size(kPlaces); ++i) {
        sum += kWeights[i] *
               (density(d, middle - half * kPlaces[i]) + density(d, middle + half * kPlaces[i]));
    }
    return sum * half;
}

// What is between two places, if `below` and `up_to` say how much is on each side of them.
struct Between {
    Parts parts{};
    // It is the difference of two numbers that are almost the same, so it has fewer digits.
    bool lost_digits = false;
};
Between between(const Parts& below, const Parts& up_to) {
    constexpr double kFew = 1e-3;
    const double outside = below.inside + up_to.outside;
    const auto difference = [outside](double a, double b) {
        return Between{{a - b, outside}, a - b < kFew * a};
    };
    if (below.inside > 0.5) return difference(below.outside, up_to.outside);
    if (up_to.inside < 0.5) return difference(up_to.inside, below.inside);
    return difference(1, outside);
}

// The sum of P(X = k) for all k from `first` to `last`
Parts sum_of_terms(const Distribution& d, double first, double last) {
    constexpr double kMostTerms = 5000;
    if (first > last) return {0, 1};
    if (first == smallest(d)) return up_to(d, last);
    const auto [parts, lost_digits] = between(up_to(d, first - 1), up_to(d, last));
    if (!lost_digits || last - first >= kMostTerms) return parts;
    double sum = 0;
    for (double k = first; k <= last; ++k) sum += density(d, k);
    return {sum, parts.outside};
}

// ---- Back from a probability ----

// A place where P(X ≤ x) is p, between two others. The logarithm of the smaller part is what is
// compared, so that 0.999999999 has as many digits as 0.000000001; and x itself is e^u for those
// that are never negative, because they can be as small as 10^-300.
double continuous_quantile(const Distribution& d, double p, double rest) {
    const bool is_lower = p <= rest;
    const double wanted = is_lower ? p : rest;
    const auto difference = [&](double x) {
        const Parts parts = up_to(d, x);
        return is_lower ? std::log(parts.inside / wanted) : std::log(wanted / parts.outside);
    };
    double x = 0;
    if (d.kind == Normal) {
        const Distribution standard;
        x = crossing(
            [&](double z) {
                const Parts parts = up_to(standard, z);
                return is_lower ? std::log(parts.inside / wanted)
                                : std::log(wanted / parts.outside);
            },
            is_lower ? -39 : 0, is_lower ? 0 : 39);
        return d.first + d.second * x;
    }
    if (d.kind == Student && p == rest) return 0;
    const double sign = d.kind == Student && is_lower ? -1 : 1;
    constexpr double kFar = 700;  // e^700 is almost the largest double
    x = sign *
        std::exp(crossing([&](double u) { return difference(sign * std::exp(u)); }, -kFar, kFar));
    // The last digits, which e^u has lost if u is large
    for (int i = 0; i < 2; ++i) {
        const Parts parts = up_to(d, x);
        const double slope = density(d, x);
        const double step = (is_lower ? parts.inside - p : rest - parts.outside) / slope;
        if (!(slope > 0) || !(std::fabs(step) < 1e-9 * std::fabs(x))) break;
        x -= step;
    }
    return x;
}

double discrete_quantile(const Distribution& d, double p, double rest) {
    const auto reaches = [&](double k) {
        const Parts parts = up_to(d, k);
        return p <= rest ? parts.inside >= p : parts.outside <= rest;
    };
    double low = smallest(d);
    if (reaches(low)) return low;
    double high = low;
    for (double step = 1; !reaches(high); step *= 2) {
        low = high;
        high = std::min(high + step, largest(d));
        if (high == low || high > 1e300) return high;
    }
    while (high - low > 1) {
        const double middle = std::floor(low + (high - low) / 2);
        if (middle == low || middle == high) break;  // there are no whole numbers between them
        (reaches(middle) ? high : low) = middle;
    }
    return high;
}

// Where the curve is highest, or the bar.
double mode(const Distribution& d) {
    switch (d.kind) {
        case Normal:
        case Uniform:
            return d.first;
        case Binomial:
            return std::min(std::floor((d.first + 1) * d.second), d.first);
        case Geometric:
            return 1;
        case Poisson:
            return std::floor(d.first);
        case ChiSquared:
            return std::max(d.first - 2, 0.0);
        case Fisher:
            return std::max(d.first - 2, 0.0) / d.first * d.second / (d.second + 2);
        case Student:
        case Exponential:
            return 0;
    }
    return 0;  // not reached
}

}  // namespace

std::size_t count_of_numbers(DistributionKind kind) {
    return kind == Normal || kind == Binomial || kind == Fisher || kind == Uniform ? 2 : 1;
}

bool is_discrete(DistributionKind kind) {
    return kind == Binomial || kind == Geometric || kind == Poisson;
}

std::expected<Distribution, std::size_t> make_distribution(DistributionKind kind, double first,
                                                           double second) {
    const auto is_positive = [](double x) { return x > 0 && std::isfinite(x); };
    const auto is_probability = [](double x) { return x >= 0 && x <= 1; };
    bool good = is_positive(first) && first <= kLargest;  // as the first number of most
    bool second_good = true;
    switch (kind) {
        case Normal:
            good = std::isfinite(first);
            second_good = is_positive(second);
            break;
        case Binomial:
            first = without_rounding(first);
            good = good && is_whole(first);
            second_good = is_probability(second);
            break;
        case Geometric:
            good = is_probability(first) && first > 0;
            break;
        case Uniform:
            good = std::isfinite(first);
            second_good = second > first && std::isfinite(second - first);
            break;
        case Fisher:
            second_good = is_positive(second);
            break;
        case Student:
        case Exponential:
            good = is_positive(first);
            break;
        case Poisson:
        case ChiSquared:
            break;
    }
    if (!good) return std::unexpected(0);
    if (!second_good) return std::unexpected(1);
    return Distribution{kind, first, second};
}

Parts up_to(const Distribution& d, double x) {
    if (is_discrete(d.kind)) x = std::floor(without_rounding(x));
    if (x < smallest(d)) return {0, 1};
    if (x >= largest(d)) return {1, 0};
    switch (d.kind) {
        case Normal:
            return normal((x - d.first) / d.second);
        case Binomial:
            return swapped(beta_parts(x + 1, d.first - x, d.second, 1 - d.second));
        case Geometric:
            return exponential(-x * std::log1p(-d.first));
        case Poisson:
            return swapped(gamma_parts(x + 1, d.first));
        case Student:
            return student(x, d.first);
        case ChiSquared:
            return gamma_parts(d.first / 2, x / 2);
        case Fisher:
            return fisher(x, d.first, d.second);
        case Uniform:
            return {(x - d.first) / (d.second - d.first), (d.second - x) / (d.second - d.first)};
        case Exponential:
            return exponential(d.first * x);
    }
    return {};  // not reached
}

Parts probability(const Distribution& d, const Range& range) {
    if (is_discrete(d.kind)) {
        const double from = without_rounding(range.from);
        const double to = without_rounding(range.to);
        return sum_of_terms(
            d, std::max(range.with_from ? std::ceil(from) : std::floor(from) + 1, smallest(d)),
            std::min(range.with_to ? std::floor(to) : std::ceil(to) - 1, largest(d)));
    }
    const double from = std::max(range.from, smallest(d));
    const double to = std::min(range.to, largest(d));
    if (!(from < to)) return {0, 1};
    const auto [parts, lost_digits] = between(up_to(d, from), up_to(d, to));
    if (d.kind == Uniform) return {(to - from) / (d.second - d.first), parts.outside};
    if (d.kind == Exponential) {
        return {std::exp(-d.first * from) * -std::expm1(-d.first * (to - from)), parts.outside};
    }
    return lost_digits ? Parts{short_integral(d, from, to), parts.outside} : parts;
}

double density(const Distribution& d, double x) {
    if (std::isinf(x)) return 0;
    if (is_discrete(d.kind)) {
        x = without_rounding(x);
        if (!is_whole(x)) return 0;
    }
    if (x < smallest(d) || x > largest(d)) return 0;
    // At 0, the curves of χ² and F start from infinity, from a number or from 0.
    const auto start = [&](double height) {
        return d.first < 2 ? kInfinity : d.first == 2 ? height : 0;
    };
    switch (d.kind) {
        case Normal: {
            const double z = (x - d.first) / d.second;
            return std::exp(-z * z / 2) / (d.second * std::sqrt(2 * std::numbers::pi));
        }
        case Binomial:
            return binomial_term(x, d.first - x, d.second, 1 - d.second);
        case Geometric:
            return x == 1 ? d.first : d.first * std::exp((x - 1) * std::log1p(-d.first));
        case Poisson:
            return poisson_term(x, d.first);
        case Student:
            return student_term(x, d.first);
        case ChiSquared:
            if (x == 0) return start(0.5);
            return poisson_term(d.first / 2, x / 2) * d.first / x / 2;
        case Fisher: {
            if (x == 0) return start(1);
            const double a = d.first / 2;
            const double b = d.second / 2;
            const double ratio = a / b * x;
            if (std::isinf(ratio)) return 0;
            return binomial_term(a, b, ratio / (1 + ratio), 1 / (1 + ratio)) * a * b / (a + b) / x;
        }
        case Uniform:
            return 1 / (d.second - d.first);
        case Exponential:
            return d.first * std::exp(-d.first * x);
    }
    return 0;  // not reached
}

std::optional<double> mean(const Distribution& d) {
    switch (d.kind) {
        case Normal:
        case Poisson:
        case ChiSquared:
            return d.first;
        case Binomial:
            return d.first * d.second;
        case Geometric:
        case Exponential:
            return 1 / d.first;
        case Student:
            if (d.first <= 1) return std::nullopt;
            return 0;
        case Fisher:
            if (d.second <= 2) return std::nullopt;
            return d.second / (d.second - 2);
        case Uniform:
            return d.first + (d.second - d.first) / 2;
    }
    return std::nullopt;  // not reached
}

std::optional<double> variance(const Distribution& d) {
    switch (d.kind) {
        case Normal:
            return d.second * d.second;
        case Poisson:
            return d.first;
        case ChiSquared:
            return 2 * d.first;
        case Binomial:
            return d.first * d.second * (1 - d.second);
        case Geometric:
            return (1 - d.first) / (d.first * d.first);
        case Exponential:
            return 1 / (d.first * d.first);
        case Student:
            if (d.first <= 2) return std::nullopt;
            return d.first / (d.first - 2);
        case Fisher: {
            const double b = d.second;
            if (b <= 4) return std::nullopt;
            return 2 * b * b * (d.first + b - 2) / (d.first * (b - 2) * (b - 2) * (b - 4));
        }
        case Uniform:
            return (d.second - d.first) * (d.second - d.first) / 12;
    }
    return std::nullopt;  // not reached
}

double quantile(const Distribution& d, double p, double rest) {
    if (!(p > 0)) return smallest(d);
    if (!(rest > 0)) return largest(d);
    if (is_discrete(d.kind)) return discrete_quantile(d, p, rest);
    if (d.kind == Uniform) {
        const double width = d.second - d.first;
        return p < rest ? d.first + p * width : d.second - rest * width;
    }
    if (d.kind == Exponential) {
        return (p < rest ? -std::log1p(-p) : -std::log(rest)) / d.first;
    }
    return continuous_quantile(d, p, rest);
}

View good_view(const Distribution& d) {
    // What is left out on each side, if the distribution goes on forever
    constexpr double kLeftOut = 0.002;
    View view;
    switch (d.kind) {
        case Normal:
            view = {d.first - 4 * d.second, d.first + 4 * d.second};
            break;
        case Student: {
            const double width = d.first > 3 ? 4 * std::sqrt(d.first / (d.first - 2)) : 7;
            view = {-width, width};
            break;
        }
        case Uniform: {
            const double beside = (d.second - d.first) / 4;
            view = {d.first - beside, d.second + beside};
            break;
        }
        default:
            view = {quantile(d, kLeftOut, 1 - kLeftOut), quantile(d, 1 - kLeftOut, kLeftOut)};
            // From 0 on, unless that is far away
            if (view.from < 0.3 * view.to || (is_discrete(d.kind) && view.to < 20)) view.from = 0;
            // F with few degrees of freedom has some very large values.
            if (d.kind == Fisher) view.to = std::min(view.to, 8 * quantile(d, 0.5, 0.5));
            if (d.kind == Binomial && d.first <= 20) view = {0, d.first};
            break;
    }
    view.top = density(d, mode(d));
    if (std::isinf(view.top)) view.top = density(d, quantile(d, 0.25, 0.75));
    return view;
}

double crossing(const std::function<double(double)>& f, double a, double b) {
    double at_a = f(a);
    double at_b = f(b);
    double c = a;  // f has different signs at b and at c, and b is the better one of the two
    double at_c = at_a;
    double step = b - a;
    double step_before = step;
    constexpr int kMostSteps = 300;
    for (int i = 0; i < kMostSteps; ++i) {
        if ((at_b > 0) == (at_c > 0)) {
            c = a;
            at_c = at_a;
            step = step_before = b - a;
        }
        if (std::fabs(at_c) < std::fabs(at_b)) {
            a = std::exchange(b, c);
            c = a;
            at_a = std::exchange(at_b, at_c);
            at_c = at_a;
        }
        const double last_digit = std::numeric_limits<double>::epsilon() / 2 * std::fabs(b);
        const double half = (c - b) / 2;
        if (at_b == 0 || std::fabs(half) <= last_digit) break;
        double next = half;
        double before = half;
        if (std::fabs(step_before) >= last_digit && std::fabs(at_a) > std::fabs(at_b) &&
            std::isfinite(at_a)) {
            // A straight line through two places, or a parabola through three
            const double ratio = at_b / at_a;
            double above = 2 * half * ratio;
            double below = 1 - ratio;
            if (a != c) {
                const double q = at_a / at_c;
                const double r = at_b / at_c;
                above = ratio * (2 * half * q * (q - r) - (b - a) * (r - 1));
                below = (q - 1) * (r - 1) * (ratio - 1);
            }
            if (above > 0) below = -below;
            above = std::fabs(above);
            if (2 * above < std::min(3 * half * below - std::fabs(last_digit * below),
                                     std::fabs(step_before * below))) {
                next = above / below;
                before = step;
            }
        }
        step_before = before;
        step = next;
        a = b;
        at_a = at_b;
        b +=
            std::fabs(step) > last_digit ? step : std::copysign(std::max(last_digit, 1e-320), half);
        at_b = f(b);
    }
    return b;
}

}  // namespace calc::stats
