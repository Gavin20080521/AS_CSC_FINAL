#include "gamma_beta.hpp"

#include <cmath>
#include <numbers>

namespace calc::stats {
namespace {

// The series and the fractions below stop when a step changes nothing but the last digit any more.
// That takes some √n steps, so this is only for numbers that are far too large.
constexpr int kMostSteps = 10'000'000;
constexpr double kEnough = 3e-16;

// ln(n!) less Stirling's formula, ln(√(2πn) (n/e)^n), for any n > 0. With this and deviance(), the
// large numbers in a probability such as 1000!/(500! 500!) / 2^1000 never appear, so it keeps its
// digits (C. Loader, Fast and Accurate Computation of Binomial Probabilities, 2000).
double stirling_error(double n) {
    constexpr double kLnRoot2Pi = 0.91893853320467274178;
    if (n <= 15) return std::lgamma(n + 1) - (n + 0.5) * std::log(n) + n - kLnRoot2Pi;
    constexpr double kSeries[] = {1.0 / 12,    -1.0 / 360, 1.0 / 1260,
                                  -1.0 / 1680, 1.0 / 1188, -691.0 / 360360};
    double sum = 0;
    for (int i = 5; i >= 0; --i) sum = kSeries[i] + sum / (n * n);
    return sum / n;
}

// x ln(x/m) + m - x, which is 0 for x = m and has all of its digits next to it too.
double deviance(double x, double m) {
    if (std::fabs(x - m) >= 0.1 * (x + m)) return x * std::log(x / m) + m - x;
    const double v = (x - m) / (x + m);
    double sum = (x - m) * v;
    double power = 2 * x * v;
    for (int j = 3;; j += 2) {
        power *= v * v;
        const double next = sum + power / j;
        if (next == sum) return sum;
        sum = next;
    }
}

// The continued fraction with which x^a y^b / B(a, b) is divided to give the incomplete beta
// function, for x ≤ a/(a + b) (A. R. DiDonato and A. H. Morris, Significant Digit Computation of
// the Incomplete Beta Function Ratios, 1992). It uses the smaller one of x and y = 1 - x where the
// other one has too few digits.
double beta_fraction(double a, double b, double x, double y) {
    const double distance = x < y ? a - (a + b) * x : (a + b) * y - b;
    double fraction = a / (a + 1) * (distance + 1);
    double c = fraction;
    double d = 0;
    for (int n = 1; n < kMostSteps; ++n) {
        const double middle = a + 2 * n - 1;
        const double above =
            n * ((a + n - 1) / middle) * ((a + b + n - 1) / middle * x) * ((b - n) * x);
        const double below =
            n + n * ((b - n) / middle * x) + (a + n) / (middle + 2) * (distance + 1 + n * (1 + y));
        d = 1 / (below + above * d);
        c = below + above / c;
        fraction *= c * d;
        if (std::fabs(c * d - 1) < kEnough) break;
    }
    return fraction;
}

}  // namespace

double poisson_term(double x, double m) {
    if (m == 0) return x == 0 ? 1 : 0;
    if (x == 0) return std::exp(-m);
    return std::exp(-stirling_error(x) - deviance(x, m)) / std::sqrt(2 * std::numbers::pi * x);
}

double binomial_term(double k, double rest, double p, double q) {
    if (p == 0) return k == 0 ? 1 : 0;
    if (q == 0) return rest == 0 ? 1 : 0;
    // q^n and p^n, from the smaller one of the two, which has more digits behind the point
    if (k == 0) return std::exp(rest * (p < q ? std::log1p(-p) : std::log(q)));
    if (rest == 0) return std::exp(k * (q < p ? std::log1p(-q) : std::log(p)));
    const double n = k + rest;
    const double logarithm = stirling_error(n) - stirling_error(k) - stirling_error(rest) -
                             deviance(k, n * p) - deviance(rest, n * q);
    return std::exp(logarithm) * std::sqrt((1 / k + 1 / rest) / (2 * std::numbers::pi));
}

double student_term(double t, double freedom) {
    const double ratio = t * t / freedom;
    if (std::isinf(ratio)) return 0;
    const double above = (freedom + 1) / 2;
    const double below = freedom / 2;
    const double logarithm = stirling_error(above) - stirling_error(below) -
                             deviance(below, above) - below * std::log1p(ratio);
    return std::exp(logarithm) / std::sqrt(2 * std::numbers::pi * (1 + ratio));
}

Parts gamma_parts(double a, double x) {
    if (!(x > 0)) return {0, 1};
    if (std::isinf(x)) return {1, 0};
    const double term = poisson_term(a, x);
    if (x < a + 1) {  // 1 + x/(a + 1) + x²/((a + 1)(a + 2)) + …
        double sum = 1;
        double next = 1;
        for (int i = 1; i < kMostSteps && next > kEnough * sum; ++i) {
            next *= x / (a + i);
            sum += next;
        }
        return {term * sum, 1 - term * sum};
    }
    // Legendre's continued fraction, as W. J. Lentz calculates it
    double b = x + 1 - a;
    double c = std::numeric_limits<double>::infinity();
    double d = 1 / b;
    double fraction = d;
    for (int i = 1; i < kMostSteps; ++i) {
        const double above = -i * (i - a);
        b += 2;
        d = 1 / (above * d + b);
        c = b + above / c;
        fraction *= c * d;
        if (std::fabs(c * d - 1) < kEnough) break;
    }
    return {1 - term * a * fraction, term * a * fraction};
}

Parts beta_parts(double a, double b, double x, double y) {
    if (!(x > 0)) return {0, 1};
    if (!(y > 0)) return {1, 0};
    const double term = binomial_term(a, b, x, y) * a * (b / (a + b));  // x^a y^b / B(a, b)
    if (x <= a / (a + b)) {
        const double inside = term / beta_fraction(a, b, x, y);
        return {inside, 1 - inside};
    }
    const double outside = term / beta_fraction(b, a, y, x);
    return {1 - outside, outside};
}

}  // namespace calc::stats
