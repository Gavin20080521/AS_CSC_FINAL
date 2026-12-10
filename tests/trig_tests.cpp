// Tests for sin, cos, tan and their inverses in radians and degrees: rules N14-N17 in
// docs/01-requirements.md. The reference values in comments were computed with bc to 60
// digits; each literal is the double nearest to that value.

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <cmath>
#include <limits>
#include <numbers>
#include <optional>

#include "calc/expr/trig.hpp"

using namespace calc::expr;
using Catch::Matchers::WithinULP;
using std::numbers::pi;

namespace {

constexpr AngleMode kRad = AngleMode::Radians;
constexpr AngleMode kDeg = AngleMode::Degrees;

// The distance from x to the next double away from 0.
double gap_at(double x) {
    const double size = std::fabs(x);
    return std::nextafter(size, std::numeric_limits<double>::infinity()) - size;
}

}  // namespace

TEST_CASE("Degrees: whole and quarter turns are taken off exactly (N14)") {
    // The examples of step 7: exact, not just close.
    CHECK(sine(30, kDeg) == 0.5);
    CHECK(cosine(90, kDeg) == 0);
    CHECK(sine(180, kDeg) == 0);
    CHECK(tangent(45, kDeg) == 1.0);
    // Converting to radians first gives 1.2e-16 instead of 0 (experiment [4] in 01).
    CHECK(std::sin(180 * (pi / 180)) != 0);

    // Every multiple of 30 degrees from -720 to 720: sin and cos are 0, 1/2 or 1 (exactly)
    // or sqrt(3)/2 (the nearest double), with a sign. The table holds sin(30 * m) for
    // m = 0 to 11, and cos(x) = sin(x + 90).
    const double half_sqrt3 = std::numbers::sqrt3 / 2;
    const double sin_table[12] = {0, 0.5,  half_sqrt3,  1,  half_sqrt3,  0.5,
                                  0, -0.5, -half_sqrt3, -1, -half_sqrt3, -0.5};
    for (int m = -24; m <= 24; ++m) {
        const double x = 30.0 * m;
        INFO("x = " << x);
        CHECK(sine(x, kDeg) == sin_table[(m % 12 + 12) % 12]);
        CHECK(cosine(x, kDeg) == sin_table[((m + 3) % 12 + 12) % 12]);
    }

    // The odd multiples of 45: sin and cos are sqrt(2)/2 with a sign, and tan is 1 or -1.
    const double half_sqrt2 = std::numbers::sqrt2 / 2;
    for (int m = -15; m <= 15; m += 2) {
        const double x = 45.0 * m;
        INFO("x = " << x);
        CHECK(std::fabs(sine(x, kDeg)) == half_sqrt2);
        CHECK(std::fabs(cosine(x, kDeg)) == half_sqrt2);
        const std::optional<double> tan = tangent(x, kDeg);
        REQUIRE(tan.has_value());
        CHECK(std::fabs(*tan) == 1);
    }

    // The other multiples of 15: sin(15) = 0.258819045102520762348..., cos(15) =
    // 0.965925826289068286749...; each of these angles has one of them as its sin or cos.
    const double sin15 = 0.25881904510252074;
    const double cos15 = 0.9659258262890683;
    for (int m = -47; m <= 47; m += 2) {
        if (m % 3 == 0) continue;  // 45 * odd, done above
        const double x = 15.0 * m;
        INFO("x = " << x);
        const double s = std::fabs(sine(x, kDeg));
        const bool small = s < 0.5;
        CHECK_THAT(s, WithinULP(small ? sin15 : cos15, 1));
        CHECK_THAT(std::fabs(cosine(x, kDeg)), WithinULP(small ? cos15 : sin15, 1));
    }
}

TEST_CASE("Degrees: angles near a quarter turn keep all their digits (N14)") {
    // 90 - 89.9999999 is exact, so cos(89.9999999) is computed as sin of the small angle.
    // The exact value is 1.74532914837731509877e-9. Converting 89.9999999 to radians first
    // gives 1.7453292757e-9, wrong from the 8th digit on.
    const double exact = 1.7453291483773151e-09;
    CHECK_THAT(cosine(89.9999999, kDeg), WithinULP(exact, 1));
    CHECK(std::fabs(std::cos(89.9999999 * (pi / 180)) / exact - 1) > 1e-8);
    // Whole turns are taken off exactly however large x is: fmod(1e22, 360) = 280, and
    // sin(280) = -cos(10) = -0.984807753012208059...
    CHECK_THAT(sine(1e22, kDeg), WithinULP(-0.984807753012208, 1));
    // sin is odd and cos is even.
    CHECK(sine(-30, kDeg) == -0.5);
    CHECK(cosine(-60, kDeg) == 0.5);
}

TEST_CASE("Degrees: tan is undefined at the odd multiples of 90 (N16)") {
    for (const double x : {90.0, -90.0, 270.0, -270.0, 450.0, 810.0, 90.0 + 360 * 1e6}) {
        INFO("x = " << x);
        CHECK_FALSE(tangent(x, kDeg).has_value());
    }
    CHECK(tangent(180, kDeg) == 0.0);
    CHECK(tangent(-45, kDeg) == -1.0);
    CHECK(tangent(225, kDeg) == 1.0);
    // tan(89.999) = 57295.7795069909781118...
    CHECK_THAT(*tangent(89.999, kDeg), WithinULP(57295.77950699098, 4));
}

TEST_CASE("Radians: a multiple of pi rounded to a double counts as exact (N15)") {
    // The double pi is 1.2e-16 less than π, so std::sin(pi) is 1.2e-16.
    CHECK(std::sin(pi) != 0);
    CHECK(sine(pi, kRad) == 0);
    CHECK(cosine(pi / 2, kRad) == 0);
    CHECK(sine(-2 * pi, kRad) == 0);
    CHECK(cosine(3 * pi / 2, kRad) == 0);
    CHECK(tangent(pi, kRad) == 0.0);
    CHECK_FALSE(tangent(pi / 2, kRad).has_value());
    CHECK_FALSE(tangent(-pi / 2, kRad).has_value());
    // Other ways to write a multiple of pi or of pi/2.
    for (const double x : {pi + pi / 2, 2 * pi - pi / 2, pi * 1.5, std::asin(1.0) * 3}) {
        INFO("x = " << x);
        CHECK(cosine(x, kRad) == 0);
    }
    for (const double x : {std::acos(-1.0), std::atan(1.0) * 4, 180 * pi / 180}) {
        INFO("x = " << x);
        CHECK(sine(x, kRad) == 0);
    }
    // Results of 1 and -1 need no rule: they come out exactly anyway.
    CHECK(std::sin(pi / 2) == 1);
    CHECK(sine(pi / 2, kRad) == 1);
    CHECK(cosine(pi, kRad) == -1);
    CHECK(sine(3 * pi / 2, kRad) == -1);

    // Every n*pi up to the limit, and every n*pi/2, calculated as calc does.
    for (double n = 1; n * pi <= kMaxSnappedRadians; ++n) {
        if (sine(n * pi, kRad) != 0 || sine(-n * pi, kRad) != 0) FAIL("n*pi, n = " << n);
        const double half = n * pi / 2;
        const double value = std::fmod(n, 2) == 1 ? cosine(half, kRad) : sine(half, kRad);
        if (value != 0) FAIL("n*pi/2, n = " << n);
    }
}

TEST_CASE("Radians: other numbers keep their values (N15)") {
    // No whole number up to 10^6, and no number with one or two decimals up to 10^5 and
    // 10^4, is within its rounding error of a multiple of pi or of an odd multiple of pi/2.
    for (double n = 1; n <= 1e6; ++n) {
        for (const double x : {n, n / 10, n / 100}) {
            if (sine(x, kRad) != std::sin(x) || cosine(x, kRad) != std::cos(x)) {
                FAIL("x = " << x);
            }
        }
    }
    // Typed digits of π are not π: the result is small but not 0.
    CHECK(sine(3.14159265358979, kRad) == std::sin(3.14159265358979));
    CHECK(sine(3.14159265358979, kRad) > 3e-15);
    // Near 0, sin(x) is about x; x is never "a multiple of pi".
    CHECK(sine(1e-300, kRad) == 1e-300);
    CHECK(sine(std::numeric_limits<double>::denorm_min(), kRad) ==
          std::numeric_limits<double>::denorm_min());
}

TEST_CASE("Radians: the rule stops at 10^6 (N15)") {
    // 80143857 is the first whole number whose sine is smaller than the gap at it: without
    // the limit, it would count as a multiple of pi.
    const double x = 80143857;
    CHECK(std::fabs(std::sin(x)) < gap_at(x));
    CHECK(sine(x, kRad) == std::sin(x));
    // Just below and just above the limit.
    CHECK(318309 * pi <= kMaxSnappedRadians);
    CHECK(sine(318309 * pi, kRad) == 0);
    CHECK(318310 * pi > kMaxSnappedRadians);
    CHECK(sine(318310 * pi, kRad) == std::sin(318310 * pi));
    CHECK(sine(318310 * pi, kRad) != 0);
    // Very large numbers still give the sine of the double itself.
    CHECK(sine(1e22, kRad) == std::sin(1e22));
}

TEST_CASE("Inverse functions: radians, and exact whole degrees (N17)") {
    CHECK(arcsine(1, kRad) == pi / 2);
    CHECK(arccosine(-1, kRad) == pi);
    CHECK(arctangent(1, kRad) == pi / 4);
    CHECK(arcsine(0.5, kRad) == std::asin(0.5));

    // Converting to degrees would give 29.999999999999996 and 59.999999999999993.
    CHECK(std::asin(0.5) * (180 / pi) != 30);
    CHECK(std::acos(0.5) * (180 / pi) != 60);
    // The inputs whose results are whole numbers of degrees give them exactly.
    CHECK(arcsine(-1, kDeg) == -90);
    CHECK(arcsine(-0.5, kDeg) == -30);
    CHECK(arcsine(0, kDeg) == 0);
    CHECK(arcsine(0.5, kDeg) == 30);
    CHECK(arcsine(1, kDeg) == 90);
    CHECK(arccosine(-1, kDeg) == 180);
    CHECK(arccosine(-0.5, kDeg) == 120);
    CHECK(arccosine(0, kDeg) == 90);
    CHECK(arccosine(0.5, kDeg) == 60);
    CHECK(arccosine(1, kDeg) == 0);
    CHECK(arctangent(-1, kDeg) == -45);
    CHECK(arctangent(0, kDeg) == 0);
    CHECK(arctangent(1, kDeg) == 45);
    // Other inputs are converted: asin(0.25) = 14.4775121859299238787... degrees.
    CHECK_THAT(arcsine(0.25, kDeg), WithinULP(14.477512185929925, 2));
    CHECK(arctangent(1e300, kDeg) == 90);
    // There and back: sin(30) is exactly 0.5, and asin(0.5) exactly 30.
    CHECK(arcsine(sine(30, kDeg), kDeg) == 30);
    CHECK(arccosine(cosine(120, kDeg), kDeg) == 120);
}
