#include "complex_math.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

#include "calc/expr/arithmetic.hpp"
#include "calc/expr/wide.hpp"

namespace calc::sheet {
namespace {

using expr::AngleMode;
using expr::Wide;

// The most that one rounding changes a number, relative to its size.
constexpr double kRounding = 0x1p-53;
// What is calculated in a few steps, or by a function such as sin(), is rounded a little more.
constexpr double kOfFunction = 4 * kRounding;

// ---- Numbers without their errors ----

double size_of(const Complex& z) { return std::hypot(z.re, z.im); }

Complex scaled(const Complex& z, double factor) { return {z.re * factor, z.im * factor}; }

// a·b - c·d with all its digits, also if the two products are almost the same (W. Kahan).
double difference_of_products(double a, double b, double c, double d) {
    const double second = c * d;
    const double left_out = std::fma(-c, d, second);
    return std::fma(a, b, -second) + left_out;
}

Complex product(const Complex& a, const Complex& b) {
    return {difference_of_products(a.re, b.re, a.im, b.im),
            difference_of_products(a.re, b.im, -a.im, b.re)};
}

// a/b is a·(b with the other sign before its i)/|b|². With b between 1 and 2, no square is too
// large or too small.
Complex quotient(const Complex& a, const Complex& b) {
    const int k = std::ilogb(std::max(std::fabs(b.re), std::fabs(b.im)));
    const Complex c{std::ldexp(b.re, -k), std::ldexp(b.im, -k)};
    const double square = c.re * c.re + c.im * c.im;
    return {std::ldexp(difference_of_products(a.re, c.re, -a.im, c.im) / square, -k),
            std::ldexp(difference_of_products(a.im, c.re, a.re, c.im) / square, -k)};
}

// ---- Errors ----

// With 0 for a part that is nothing but rounding. Never -0, which would put a negative number below
// the others, where its square root is another one.
RoundedComplex settled(RoundedComplex z) {
    if (std::fabs(z.value.re) <= z.error.re) z.value.re = 0;
    if (std::fabs(z.value.im) <= z.error.im) z.value.im = 0;
    return z;
}

double times(double size, double error) { return error == 0 ? 0 : std::fabs(size) * error; }

// How far a function can be off for a z that is off by this, where `slope` is its derivative at z.
Complex passed_on(const Complex& slope, const Complex& error) {
    return {times(slope.re, error.re) + times(slope.im, error.im),
            times(slope.im, error.re) + times(slope.re, error.im)};
}
Complex sum(const Complex& a, const Complex& b) { return {a.re + b.re, a.im + b.im}; }

// The value of a function, with its own rounding too.
RoundedComplex function_value(const Complex& value, const Complex& error) {
    return settled({value,
                    {error.re + kOfFunction * std::fabs(value.re),
                     error.im + kOfFunction * std::fabs(value.im)}});
}

// Whether a·b + c·d needs no rounding.
bool is_exact(double a, double b, double c, double d) {
    const double first = a * b;
    const double second = c * d;
    return std::fma(a, b, -first) == 0 && std::fma(c, d, -second) == 0 &&
           expr::sum_of(first, second).low == 0;
}

// ---- Angles ----

// One degree, or one radian, in radians
double unit(AngleMode mode) { return mode == AngleMode::Degrees ? std::numbers::pi / 180 : 1; }

struct SineCosine {
    double sine;
    double cosine;
};
SineCosine sine_cosine(double angle, AngleMode mode) {
    return {expr::sine(angle, mode), expr::cosine(angle, mode)};
}

}  // namespace

RoundedComplex rounded(const Complex& value) {
    const auto error = [](double part) {
        const bool exact = std::trunc(part) == part && std::fabs(part) <= 0x1p53;
        return exact || !std::isfinite(part) ? 0 : 2 * kRounding * std::fabs(part);
    };
    return settled({value, {error(value.re), error(value.im)}});
}

RoundedComplex with_real_value(double value, const RoundedComplex& same) {
    return settled({{value, 0}, {same.error.re, 0}});
}

RoundedComplex real_power(double value, const RoundedComplex& base,
                          const RoundedComplex& exponent) {
    RoundedComplex power = rounded(value);
    const double size = std::fabs(base.value.re);
    if (size == 0) return power;
    const double relative =
        times(exponent.value.re / size, base.error.re) + times(std::log(size), exponent.error.re);
    power.error.re += times(value, relative);
    return settled(power);
}

RoundedComplex operator+(const RoundedComplex& a, const RoundedComplex& b) {
    const Wide re = expr::sum_of(a.value.re, b.value.re);
    const Wide im = expr::sum_of(a.value.im, b.value.im);
    return settled({{re.high, im.high},
                    {a.error.re + b.error.re + std::fabs(re.low),
                     a.error.im + b.error.im + std::fabs(im.low)}});
}

RoundedComplex operator-(const RoundedComplex& a) {
    return settled({{-a.value.re, -a.value.im}, a.error});
}
RoundedComplex operator-(const RoundedComplex& a, const RoundedComplex& b) { return a + -b; }

RoundedComplex operator*(const RoundedComplex& a, const RoundedComplex& b) {
    const Complex value = product(a.value, b.value);
    const Complex error = sum(passed_on(b.error, a.error),
                              sum(passed_on(b.value, a.error), passed_on(a.value, b.error)));
    const auto rounding = [](double whole, bool exact) {
        return exact ? 0 : kOfFunction * std::fabs(whole);
    };
    const auto [p, q] = a.value;
    const auto [r, s] = b.value;
    return settled({value,
                    {error.re + rounding(value.re, is_exact(p, r, -q, s)),
                     error.im + rounding(value.im, is_exact(p, s, q, r))}});
}

RoundedComplex operator/(const RoundedComplex& a, const RoundedComplex& b) {
    // A real b divides the two parts, so that real numbers give what they give without an i.
    const Complex value = b.is_real() ? Complex{a.value.re / b.value.re, a.value.im / b.value.re}
                                      : quotient(a.value, b.value);
    const Complex slope = quotient({1, 0}, b.value);
    return function_value(
        value, sum(passed_on(slope, a.error), passed_on(product(value, slope), b.error)));
}

RoundedComplex whole_power(const RoundedComplex& z, double n) {
    if (n < 0) {
        const RoundedComplex power = whole_power(z, -n);
        const bool too_large = !std::isfinite(size_of(power.value));
        return too_large || power.is_zero() ? RoundedComplex{} : RoundedComplex{{1, 0}} / power;
    }
    RoundedComplex result{{1, 0}};
    RoundedComplex square = z;
    while (n >= 1) {
        if (std::fmod(n, 2) == 1) result = result * square;
        n = std::floor(n / 2);
        if (n >= 1) square = square * square;
    }
    return result;
}

RoundedComplex square_root(const RoundedComplex& z) {
    if (z.is_zero()) {
        const double most = std::sqrt(size_of(z.error));
        return {{}, {most, most}};
    }
    // z/4^k is between 1/8 and 8, and its root is that of z, divided by 2^k.
    const int k = std::ilogb(std::max(std::fabs(z.value.re), std::fabs(z.value.im))) / 2;
    const double a = std::ldexp(z.value.re, -2 * k);
    const double b = std::ldexp(z.value.im, -2 * k);
    // The larger part first: the other one would lose digits if b is small.
    const double larger = std::sqrt((std::hypot(a, b) + std::fabs(a)) / 2);
    const double smaller = std::fabs(b) / (2 * larger);
    const double re = std::ldexp(a >= 0 ? larger : smaller, k);
    const double im = std::ldexp(a >= 0 ? smaller : larger, k);
    const Complex value{re, b < 0 ? -im : im};
    return function_value(value, passed_on(quotient({0.5, 0}, value), z.error));
}

RoundedComplex root(const RoundedComplex& z, double n) {
    if (n == 1) return z;
    if (n == 2 || z.is_zero()) return square_root(z);
    const expr::ArgumentValue arguments[] = {{size_of(z.value), {}}, {n, {}}};
    const double size =
        expr::apply_builtin(expr::Builtin::Root, arguments, {}, AngleMode::Radians).value_or(0);
    const auto [sine, cosine] =
        sine_cosine(std::atan2(z.value.im, z.value.re) / n, AngleMode::Radians);
    const Complex value{size * cosine, size * sine};
    return function_value(value, passed_on(quotient(scaled(value, 1 / n), z.value), z.error));
}

RoundedComplex exponential(const RoundedComplex& z) {
    const double size = std::exp(z.value.re);
    const auto [sine, cosine] = sine_cosine(z.value.im, AngleMode::Radians);
    const Complex value{size * cosine, size * sine};
    return function_value(value, passed_on(value, z.error));
}

RoundedComplex logarithm(const RoundedComplex& z) {
    const auto [a, b] = z.value;
    const double size = size_of(z.value);
    double re = 0;
    if (size > 0.5 && size < 2) {
        // Next to 1, the digits of |z|² - 1 are those that count.
        const Wide less_1 = Wide{a} * Wide{a} + Wide{b} * Wide{b} - Wide{1};
        re = std::log1p(less_1.high) / 2;
    } else if (std::isfinite(size)) {
        re = std::log(size);
    } else {
        re = std::log(std::hypot(a / 2, b / 2)) + std::numbers::ln2;
    }
    return function_value({re, std::atan2(b, a)}, passed_on(quotient({1, 0}, z.value), z.error));
}

RoundedComplex modulus(const RoundedComplex& z) {
    const double size = size_of(z.value);
    if (size == 0) return {{}, {size_of(z.error), 0}};
    const double error =
        times(z.value.re / size, z.error.re) + times(z.value.im / size, z.error.im);
    return function_value({size, 0}, {error, 0});
}

RoundedComplex argument(const RoundedComplex& z, AngleMode mode) {
    const auto [a, b] = z.value;
    // It is the second part of ln(z).
    const double error = passed_on(quotient({1, 0}, z.value), z.error).im / unit(mode);
    if (mode == AngleMode::Radians) return function_value({std::atan2(b, a), 0}, {error, 0});
    // In degrees, quarter turns are exact, and so is what expr::arctangent() knows.
    const bool flat = std::fabs(b) <= std::fabs(a);
    const double rest = expr::arctangent(flat ? b / a : a / b, mode);
    const double half_turn = b < 0 ? -180 : 180;
    const double angle = !flat ? half_turn / 2 - rest : a < 0 ? half_turn + rest : rest;
    return function_value({angle, 0}, {error, 0});
}

RoundedComplex conjugate(const RoundedComplex& z) {
    return settled({{z.value.re, -z.value.im}, z.error});
}

RoundedComplex sine(const RoundedComplex& z, AngleMode mode) {
    const auto [sine, cosine] = sine_cosine(z.value.re, mode);
    const double b = z.value.im * unit(mode);
    const Complex slope{cosine * std::cosh(b), -sine * std::sinh(b)};
    return function_value({sine * std::cosh(b), cosine * std::sinh(b)},
                          passed_on(scaled(slope, unit(mode)), z.error));
}

RoundedComplex cosine(const RoundedComplex& z, AngleMode mode) {
    const auto [sine, cosine] = sine_cosine(z.value.re, mode);
    const double b = z.value.im * unit(mode);
    const Complex slope{-sine * std::cosh(b), -cosine * std::sinh(b)};
    return function_value({cosine * std::cosh(b), -sine * std::sinh(b)},
                          passed_on(scaled(slope, unit(mode)), z.error));
}

RoundedComplex tangent(const RoundedComplex& z, AngleMode mode) {
    const auto [sine, cosine] = sine_cosine(z.value.re, mode);
    const double b = z.value.im * unit(mode);
    Complex value;
    if (std::fabs(b) > 20) {  // almost i or -i, and sinh(b)² could be too large
        value = {4 * sine * cosine * std::exp(-2 * std::fabs(b)), b < 0 ? -1.0 : 1.0};
    } else {
        const double below = cosine * cosine + std::sinh(b) * std::sinh(b);
        value = {sine * cosine / below, std::sinh(b) * std::cosh(b) / below};
    }
    const Complex slope = sum({1, 0}, product(value, value));  // 1 + tan(z)²
    return function_value(value, passed_on(scaled(slope, unit(mode)), z.error));
}

// The next three do not lose digits where others subtract numbers that are almost the same
// (W. Kahan, "Branch Cuts for Complex Elementary Functions", 1987).
RoundedComplex arcsine(const RoundedComplex& z, AngleMode mode) {
    const Complex p = square_root(RoundedComplex{{1, 0}} - z).value;
    const Complex q = square_root(RoundedComplex{{1, 0}} + z).value;
    const Complex value{std::atan2(z.value.re, difference_of_products(p.re, q.re, p.im, q.im)),
                        std::asinh(difference_of_products(p.re, q.im, p.im, q.re))};
    const Complex slope = quotient({1, 0}, product(p, q));
    return function_value(scaled(value, 1 / unit(mode)),
                          passed_on(scaled(slope, 1 / unit(mode)), z.error));
}

RoundedComplex arccosine(const RoundedComplex& z, AngleMode mode) {
    const Complex p = square_root(RoundedComplex{{1, 0}} - z).value;
    const Complex q = square_root(RoundedComplex{{1, 0}} + z).value;
    const Complex value{2 * std::atan2(p.re, q.re),
                        std::asinh(difference_of_products(q.re, p.im, q.im, p.re))};
    const Complex slope = quotient({-1, 0}, product(p, q));
    return function_value(scaled(value, 1 / unit(mode)),
                          passed_on(scaled(slope, 1 / unit(mode)), z.error));
}

RoundedComplex arctangent(const RoundedComplex& z, AngleMode mode) {
    const auto [x, y] = z.value;
    const double re = std::atan2(2 * x, difference_of_products(1 - y, 1 + y, x, x)) / 2;
    // From the distances to i and -i, where it has no value
    const double nearer = std::hypot(x, std::fabs(y) - 1);
    const double im = std::copysign(std::log1p(4 * std::fabs(y) / (nearer * nearer)) / 4, y);
    const Complex slope = quotient(quotient({1, 0}, {x, y + 1}), {x, y - 1});  // 1/(z² + 1)
    return function_value(scaled({re, im}, 1 / unit(mode)),
                          passed_on(scaled(slope, 1 / unit(mode)), z.error));
}

}  // namespace calc::sheet
