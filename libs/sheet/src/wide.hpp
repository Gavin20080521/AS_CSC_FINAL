#pragma once

// Only for the files of this library.

#include <cmath>
#include <cstddef>
#include <numbers>

namespace calc::sheet {

// A number with about 30 digits: the sum of two doubles, where `high` is the double next to it and
// `low` is the rest. (This is known as double-double arithmetic.)
struct Wide {
    double high = 0;
    double low = 0;
};

// The sum of two doubles, exactly (D. E. Knuth's two-sum).
inline Wide sum_of(double a, double b) {
    const double high = a + b;
    const double b_used = high - a;
    return {high, (a - (high - b_used)) + (b - b_used)};
}

inline Wide operator-(Wide a) { return {-a.high, -a.low}; }

inline Wide operator+(Wide a, Wide b) {
    const Wide sum = sum_of(a.high, b.high);
    return sum_of(sum.high, sum.low + a.low + b.low);
}

inline Wide operator-(Wide a, Wide b) { return a + -b; }

inline Wide operator*(Wide a, Wide b) {
    const double high = a.high * b.high;
    // fma() gives exactly what the product leaves out.
    const double low = std::fma(a.high, b.high, -high) + a.high * b.low + a.low * b.high;
    return sum_of(high, low);
}

inline Wide operator/(Wide a, Wide b) {
    const double high = a.high / b.high;
    const double low = (std::fma(-high, b.high, a.high) + a.low - high * b.low) / b.high;
    return sum_of(high, low);
}

inline constexpr Wide kHalfPi{std::numbers::pi / 2, 6.123233995736766e-17};

inline Wide square_root(Wide a) {
    const double high = std::sqrt(a.high);
    if (!(high > 0)) return {high};  // 0, or NaN
    return sum_of(high, (std::fma(-high, high, a.high) + a.low) / (2 * high));
}

// The functions below calculate with doubles, so their results have about 16 digits. But next to 0,
// where e^u - 1, ln(1 + u) and the others are almost u, what they differ from u by has 16 digits
// too: u - sin(u) is u³/6 there, and that is what is left of it in (x - sin(x))/x^3.

// c0 + c1 x + c2 x² + …
template <std::size_t N>
double polynomial(const double (&coefficients)[N], double x) {
    double sum = 0;
    for (std::size_t i = N; i-- > 0;) sum = coefficients[i] + x * sum;
    return sum;
}

// e^u - 1
inline Wide exponential_less_1(Wide u) {
    const double x = u.high;
    if (std::fabs(x) < 0.1) {  // u + u²/2! + u³/3! + …
        static constexpr double kRest[] = {1.0 / 6,      1.0 / 24,      1.0 / 120,
                                           1.0 / 720,    1.0 / 5040,    1.0 / 40320,
                                           1.0 / 362880, 1.0 / 3628800, 1.0 / 39916800};
        return u + u * u * Wide{0.5} + Wide{x * x * x * polynomial(kRest, x)};
    }
    if (std::fabs(x) < 1) {
        const double less_1 = std::expm1(x);
        return Wide{less_1} + Wide{(1 + less_1) * u.low};
    }
    // Far from 0, this keeps the digits of e^u, however small it is.
    const double value = std::exp(x);
    return sum_of(value, -1) + Wide{value * u.low};
}

inline Wide exponential(Wide u) {
    if (std::fabs(u.high) < 0.1) return Wide{1} + exponential_less_1(u);
    const double value = std::exp(u.high);
    return Wide{value} + Wide{value * u.low};
}

// ln(1 + u)
inline Wide logarithm_of_1_plus(Wide u) {
    const double x = u.high;
    if (std::fabs(x) < 0.02) {  // u - u²/2 + u³/3 - …
        static constexpr double kRest[] = {1.0 / 3,  -1.0 / 4, 1.0 / 5,   -1.0 / 6, 1.0 / 7,
                                           -1.0 / 8, 1.0 / 9,  -1.0 / 10, 1.0 / 11};
        return u - u * u * Wide{0.5} + Wide{x * x * x * polynomial(kRest, x)};
    }
    if (x < -0.5) {  // next to -1, the digits of 1 + u are partly in u.low
        const Wide sum = Wide{1} + u;
        return Wide{std::log(sum.high)} + Wide{sum.low / sum.high};
    }
    return Wide{std::log1p(x)} + Wide{u.low / (1 + x)};
}

inline Wide logarithm(Wide a) {
    if (std::fabs(a.high - 1) < 0.1) return logarithm_of_1_plus(a - Wide{1});
    return Wide{std::log(a.high)} + Wide{a.low / a.high};
}

// For an angle u in radians
struct SineCosine {
    Wide sine;           // sin(u)
    Wide cosine_less_1;  // cos(u) - 1
};

inline SineCosine sine_cosine(Wide u) {
    const double x = u.high;
    const double square = x * x;
    if (std::fabs(x) < 0.3) {
        // u - u³/3! + u⁵/5! - … and -u²/2! + u⁴/4! - …
        static constexpr double kSine[] = {
            -1.0 / 6,        1.0 / 120,        -1.0 / 5040,         1.0 / 362880,
            -1.0 / 39916800, 1.0 / 6227020800, -1.0 / 1307674368000};
        static constexpr double kCosine[] = {
            1.0 / 24,        -1.0 / 720,         1.0 / 40320,         -1.0 / 3628800,
            1.0 / 479001600, -1.0 / 87178291200, 1.0 / 20922789888000};
        return {u + Wide{x * square * polynomial(kSine, square)},
                u * u * Wide{-0.5} + Wide{square * square * polynomial(kCosine, square)}};
    }
    const double sine = std::sin(x);
    const double cosine = std::cos(x);
    if (std::fabs(u.low) > 1e-9) {  // it is up to 8 for an angle of 10^17
        const double sine_low = std::sin(u.low);
        const double cosine_low = std::cos(u.low);
        return {Wide{sine * cosine_low} + Wide{cosine * sine_low},
                Wide{cosine * cosine_low - 1} + Wide{-sine * sine_low}};
    }
    const double less_1 = cosine > 0 ? -sine * sine / (1 + cosine) : cosine - 1;
    return {Wide{sine} + Wide{cosine * u.low}, Wide{less_1} + Wide{-sine * u.low}};
}

// In radians
inline Wide arctangent(Wide u) {
    const double x = u.high;
    const double angle = std::atan(x);
    if (std::fabs(x) >= 0.3) return Wide{angle} + Wide{u.low / (1 + x * x)};
    // The angle that is still missing has the tangent (u - tan(angle))/(1 + u tan(angle)).
    const SineCosine found = sine_cosine({angle});
    const Wide cosine = Wide{1} + found.cosine_less_1;
    return Wide{angle} + (u * cosine - found.sine) / (cosine + u * found.sine);
}

inline Wide arcsine(Wide u) {
    const double x = u.high;
    const double angle = std::asin(x);
    if (std::fabs(x) > 0.9) {
        // asin(u) is π/2 - 2 asin(√((1 - u)/2)).
        Wide rest = Wide{1} + (x < 0 ? u : -u);
        if (std::fabs(rest.high) < 1e-28) rest = {};  // 1, but for rounding
        const Wide right = kHalfPi - arcsine(square_root(rest * Wide{0.5})) * Wide{2};
        return x < 0 ? -right : right;
    }
    if (std::fabs(x) >= 0.3) return Wide{angle} + Wide{u.low / std::sqrt((1 - x) * (1 + x))};
    const SineCosine found = sine_cosine({angle});
    return Wide{angle} + (u - found.sine) / (Wide{1} + found.cosine_less_1);
}

}  // namespace calc::sheet
