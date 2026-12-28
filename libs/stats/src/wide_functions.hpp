#pragma once

// Only for the files of this library.

#include <cmath>
#include <vector>

#include "calc/expr/wide.hpp"

// The functions of calc/expr/wide.hpp have 16 digits. The ones here have about 30, as the
// arithmetic has, but take 10 times as long. The last steps of a fit need them: where the sum of
// squares is almost the same everywhere, 16 digits do not show which way is down.
namespace calc::stats {

using expr::Wide;

template <class Real>
struct SineCosine {
    Real sine;
    Real cosine;
};

inline Wide times_power_of_2(Wide a, int power) {
    return {std::ldexp(a.high, power), std::ldexp(a.low, power)};
}

inline Wide wide_exponential(Wide u) {
    constexpr Wide kLn2{0.6931471805599453, 2.3190468138462996e-17};
    constexpr double kLargest = 709;
    constexpr double kSmallest = -745;
    if (!(u.high < kLargest)) return {std::exp(u.high)};
    if (u.high < kSmallest) return {};
    // e^u is 2^n e^r with a small r, and e^r is (e^(r/2^9))^(2^9). To square 1 + s, s becomes
    // 2 s + s², which keeps the digits of s.
    constexpr int kHalves = 9;
    constexpr int kTerms = 9;
    const double n = std::round(u.high / kLn2.high);
    const Wide r = times_power_of_2(u - Wide{n} * kLn2, -kHalves);
    Wide term = r;
    Wide less_1 = r;
    for (int k = 2; k <= kTerms; ++k) {
        term = term * r / Wide{static_cast<double>(k)};
        less_1 = less_1 + term;
    }
    for (int k = 0; k < kHalves; ++k) less_1 = times_power_of_2(less_1, 1) + less_1 * less_1;
    return times_power_of_2(Wide{1} + less_1, static_cast<int>(n));
}

inline Wide wide_logarithm(Wide a) {
    const double close = std::log(a.high);
    if (!std::isfinite(close)) return {close};
    // a = e^close (1 + rest), where the square of the rest does not matter any more
    return Wide{close} + (a * wide_exponential(Wide{-close}) - Wide{1});
}

inline SineCosine<Wide> wide_sine_cosine(Wide u) {
    constexpr double kLargest = 1e15;  // beyond it, not even the first digit is known
    if (!(std::fabs(u.high) < kLargest)) return {{std::nan("")}, {std::nan("")}};
    const double n = std::round(u.high / expr::kHalfPi.high);
    const Wide r = u - Wide{n} * expr::kHalfPi;
    const Wide square = -(r * r);
    Wide sine = r;
    Wide cosine{1};
    Wide sine_term = r;
    Wide cosine_term{1};
    constexpr int kTerms = 28;
    for (int k = 2; k < kTerms; k += 2) {
        cosine_term = cosine_term * square / Wide{static_cast<double>((k - 1) * k)};
        sine_term = sine_term * square / Wide{static_cast<double>(k * (k + 1))};
        cosine = cosine + cosine_term;
        sine = sine + sine_term;
    }
    switch (static_cast<int>(std::fmod(n, 4) + 4) % 4) {
        case 0:
            return {sine, cosine};
        case 1:
            return {cosine, -sine};
        case 2:
            return {-sine, -cosine};
        default:
            return {-cosine, sine};
    }
}

inline Wide wide_arctangent(Wide u) {
    const double close = std::atan(u.high);
    if (std::isinf(u.high) || std::isnan(close)) return {close};
    // The angle that is still missing has the tangent (u - tan(close))/(1 + u tan(close)).
    const auto [sine, cosine] = wide_sine_cosine({close});
    return Wide{close} + (u * cosine - sine) / (cosine + u * sine);
}

inline Wide wide_arcsine(Wide u) {
    const double close = std::asin(u.high);
    const auto [sine, cosine] = wide_sine_cosine({close});
    if (!(std::fabs(cosine.high) > 0)) return {close};
    return Wide{close} + (u - sine) / cosine;
}

inline Wide wide_power(Wide a, Wide b) {
    constexpr double kMostProducts = 16;
    const bool is_whole = b.low == 0 && std::trunc(b.high) == b.high;
    const double times = std::fabs(b.high);
    if (is_whole && times <= kMostProducts) {
        Wide product{1};
        for (double k = 0; k < times; ++k) product = product * a;
        return b.high < 0 ? Wide{1} / product : product;
    }
    if (a.high > 0) return wide_exponential(b * wide_logarithm(a));
    if (a.high < 0 && is_whole) {
        const Wide size = wide_exponential(b * wide_logarithm(-a));
        return std::fmod(times, 2) == 1 ? -size : size;
    }
    return {std::pow(a.high, b.high)};
}

// The functions that a model can use, for the numbers it is calculated with
template <class Real>
struct Functions;

template <>
struct Functions<double> {
    static double exponential(double a) { return std::exp(a); }
    static double logarithm(double a) { return std::log(a); }
    static double square_root(double a) { return std::sqrt(a); }
    static SineCosine<double> sine_cosine(double a) { return {std::sin(a), std::cos(a)}; }
    static double arctangent(double a) { return std::atan(a); }
    static double arcsine(double a) { return std::asin(a); }
    static double power(double a, double b) { return std::pow(a, b); }
    static constexpr double kQuarterTurn = expr::kHalfPi.high;
};

template <>
struct Functions<Wide> {
    static Wide exponential(Wide a) { return wide_exponential(a); }
    static Wide logarithm(Wide a) { return wide_logarithm(a); }
    static Wide square_root(Wide a) { return expr::square_root(a); }
    static SineCosine<Wide> sine_cosine(Wide a) { return wide_sine_cosine(a); }
    static Wide arctangent(Wide a) { return wide_arctangent(a); }
    static Wide arcsine(Wide a) { return wide_arcsine(a); }
    static Wide power(Wide a, Wide b) { return wide_power(a, b); }
    static constexpr Wide kQuarterTurn = expr::kHalfPi;
};

inline double high_of(double a) { return a; }
inline double high_of(Wide a) { return a.high; }
inline std::vector<double> high_parts(const std::vector<Wide>& numbers) {
    std::vector<double> high;
    for (const Wide& a : numbers) high.push_back(a.high);
    return high;
}

}  // namespace calc::stats
