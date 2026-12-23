// Tests for the integrator of the Mac app's sheet (step 20). The rules are in docs/07-mac-app.md,
// section 3: an integral shows 10 digits, and all of them must be right; if they cannot be, the
// sheet says so instead of showing a wrong number.

#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <cstddef>
#include <limits>
#include <numbers>
#include <string>
#include <string_view>

#include "calc/sheet/integral.hpp"

using calc::sheet::IntegralValue;
using calc::sheet::Integrand;
using calc::sheet::integrate;

namespace {

constexpr double kPi = std::numbers::pi;
constexpr double kNoValue = std::numeric_limits<double>::quiet_NaN();
constexpr std::string_view kInfinite = "This integral is infinite";
constexpr std::string_view kInaccurate = "This integral cannot be calculated accurately";

struct Known {
    std::string_view text;
    Integrand f;
    double from;
    double to;
    double value;
};

// The relative difference, or the difference itself near 0.
double difference(double found, double exact) {
    return exact == 0 ? std::fabs(found) : std::fabs(found - exact) / std::fabs(exact);
}

}  // namespace

TEST_CASE("Integral: all ten digits that are shown are right") {
    const Known known[] = {
        {"x^2, 0, 1", [](double x) { return x * x; }, 0, 1, 1.0 / 3},
        {"sin(x), 0, pi", [](double x) { return std::sin(x); }, 0, kPi, 2},
        {"1/(1 + x^2), 0, 1", [](double x) { return 1 / (1 + x * x); }, 0, 1, kPi / 4},
        {"e^x, 0, 1", [](double x) { return std::exp(x); }, 0, 1, std::numbers::e - 1},
        {"1/x, 1, 2", [](double x) { return 1 / x; }, 1, 2, std::numbers::ln2},
        {"x^3 - 3x, -sqrt(3), 0", [](double x) { return x * x * x - 3 * x; }, -std::sqrt(3.0), 0,
         2.25},
        {"x^2 - 3x, 0, 2", [](double x) { return x * x - 3 * x; }, 0, 2, -10.0 / 3},
        {"4.9t^2, 0, 2", [](double t) { return 4.9 * t * t; }, 0, 2, 4.9 * 8 / 3},
        {"x^9, 0, 1", [](double x) { return std::pow(x, 9); }, 0, 1, 0.1},
        {"x sin(x), 0, pi", [](double x) { return x * std::sin(x); }, 0, kPi, kPi},
        {"cos(x), 0, pi/2", [](double x) { return std::cos(x); }, 0, kPi / 2, 1},
        {"tan(x), 0, 1", [](double x) { return std::tan(x); }, 0, 1, -std::log(std::cos(1.0))},
        // Long ranges, and curves that wave many times
        {"x^2, 0, 1e6", [](double x) { return x * x; }, 0, 1e6, 1e18 / 3},
        {"1/x, 1, 1e6", [](double x) { return 1 / x; }, 1, 1e6, std::log(1e6)},
        {"1/(1 + x^2), -1000, 1000", [](double x) { return 1 / (1 + x * x); }, -1000, 1000,
         2 * std::atan(1000.0)},
        {"e^(-x^2), -10, 10", [](double x) { return std::exp(-x * x); }, -10, 10,
         std::sqrt(kPi) * std::erf(10.0)},
        {"sin(x)^2, 0, 100", [](double x) { return std::sin(x) * std::sin(x); }, 0, 100,
         50 - std::sin(200.0) / 4},
        {"sin(10x), 0, 10", [](double x) { return std::sin(10 * x); }, 0, 10,
         (1 - std::cos(100.0)) / 10},
        {"sin(100x), 0, 10", [](double x) { return std::sin(100 * x); }, 0, 10,
         (1 - std::cos(1000.0)) / 100},
        {"sin(400x), 0, 10", [](double x) { return std::sin(400 * x); }, 0, 10,
         (1 - std::cos(4000.0)) / 400},
        // Ends where the curve has no value, or is infinite
        {"sqrt(x), 0, 1", [](double x) { return std::sqrt(x); }, 0, 1, 2.0 / 3},
        {"1/sqrt(x), 0, 1", [](double x) { return 1 / std::sqrt(x); }, 0, 1, 2},
        {"ln(x), 0, 1", [](double x) { return std::log(x); }, 0, 1, -1},
        {"ln(x)^2, 0, 1", [](double x) { return std::log(x) * std::log(x); }, 0, 1, 2},
        {"sqrt(1 - x^2), -1, 1", [](double x) { return std::sqrt(1 - x * x); }, -1, 1, kPi / 2},
        {"1/sqrt(1 - x), 0, 1", [](double x) { return 1 / std::sqrt(1 - x); }, 0, 1, 2},
        {"1/sqrt(1 - x^2), 0, 1", [](double x) { return 1 / std::sqrt(1 - x * x); }, 0, 1, kPi / 2},
        {"1/sqrt(1 - x^2), -1, 1", [](double x) { return 1 / std::sqrt(1 - x * x); }, -1, 1, kPi},
        {"x^-0.9, 0, 1", [](double x) { return std::pow(x, -0.9); }, 0, 1, 10},
        {"x^-0.99, 0, 1", [](double x) { return std::pow(x, -0.99); }, 0, 1, 100},
        {"cos(x)/sqrt(x), 0, 1", [](double x) { return std::cos(x) / std::sqrt(x); }, 0, 1,
         1.8090484758005441},
        {"e^(1/x), -1, 0", [](double x) { return std::exp(1 / x); }, -1, 0, 0.14849550677592205},
        // Corners, jumps and holes inside
        {"|x - 1|, 0, 3", [](double x) { return std::fabs(x - 1); }, 0, 3, 2.5},
        {"|x - 1/3|, 0, 1", [](double x) { return std::fabs(x - 1.0 / 3); }, 0, 1, 5.0 / 18},
        {"|x|/x, -1, 2", [](double x) { return std::fabs(x) / x; }, -1, 2, 1},
        {"floor(x), 0, 3.5", [](double x) { return std::floor(x); }, 0, 3.5, 4.5},
        {"sin(x)/x, -1, 1", [](double x) { return std::sin(x) / x; }, -1, 1, 1.8921661407343660},
        {"1/sqrt(|x|), -1, 1", [](double x) { return 1 / std::sqrt(std::fabs(x)); }, -1, 1, 4},
        {"1/sqrt(|x - 1/3|), 0, 1", [](double x) { return 1 / std::sqrt(std::fabs(x - 1.0 / 3)); },
         0, 1, 2 * (std::sqrt(1.0 / 3) + std::sqrt(2.0 / 3))},
        // Zero
        {"sin(x), 0, 2pi", [](double x) { return std::sin(x); }, 0, 2 * kPi, 0},
        {"x^3, -1, 1", [](double x) { return x * x * x; }, -1, 1, 0},
        {"x, 0, 0", [](double x) { return x; }, 0, 0, 0},
    };
    for (const Known& integral : known) {
        INFO("∫(" << integral.text << ")");
        const auto found = integrate(integral.f, integral.from, integral.to);
        REQUIRE(found.has_value());
        CHECK(difference(found->value, integral.value) < 1e-11);
        // The other way round, the value is the opposite.
        const auto back = integrate(integral.f, integral.to, integral.from);
        REQUIRE(back.has_value());
        CHECK(back->value == -found->value);
        CHECK((back->area == found->area || std::isnan(found->area)));
    }
}

TEST_CASE("Integral: an infinite integral, and one with a gap, have no value") {
    struct Wrong {
        std::string_view text;
        Integrand f;
        double from;
        double to;
        std::string_view message;
    };
    const Wrong wrong[] = {
        {"1/x, 0, 1", [](double x) { return 1 / x; }, 0, 1, kInfinite},
        {"1/x, -1, 1", [](double x) { return 1 / x; }, -1, 1, kInfinite},
        {"1/x^2, -1, 1", [](double x) { return 1 / (x * x); }, -1, 1, kInfinite},
        {"1/(x - 1/3), 0, 1", [](double x) { return 1 / (x - 1.0 / 3); }, 0, 1, kInfinite},
        {"tan(x), 0, 2", [](double x) { return std::tan(x); }, 0, 2, kInfinite},
        {"e^(1/x), 0, 1", [](double x) { return std::exp(1 / x); }, 0, 1, kInfinite},
        {"x^-1.5, 0, 1", [](double x) { return std::pow(x, -1.5); }, 0, 1, kInfinite},
        {"sqrt(x), -1, 1", [](double x) { return std::sqrt(x); }, -1, 1,
         "There is no value at x = -1, so this integral cannot be calculated"},
        {"sqrt(x - 0.5), 0, 1", [](double x) { return std::sqrt(x - 0.5); }, 0, 1,
         "There is no value at x = 0, so this integral cannot be calculated"},
    };
    for (const Wrong& integral : wrong) {
        INFO("∫(" << integral.text << ")");
        const auto found = integrate(integral.f, integral.from, integral.to);
        REQUIRE_FALSE(found.has_value());
        CHECK(found.error() == integral.message);
    }
    // The message names the letter that the integral is over.
    const auto t = integrate([](double x) { return std::sqrt(x); }, -1, 1, "t");
    REQUIRE_FALSE(t.has_value());
    CHECK(t.error() == "There is no value at t = -1, so this integral cannot be calculated");
}

TEST_CASE("Integral: when the digits cannot all be right, it says so") {
    // Each of these is either right to 10 digits or refused: never a wrong number.
    const Known hard[] = {
        {"1/(x ln(x)^2), 0, 0.5", [](double x) { return 1 / (x * std::log(x) * std::log(x)); }, 0,
         0.5, 1 / std::numbers::ln2},
        {"sin(1/x), 0, 1", [](double x) { return std::sin(1 / x); }, 0, 1, 0.50406706190692837},
        {"sin(1000x), 0, 10", [](double x) { return std::sin(1000 * x); }, 0, 10,
         (1 - std::cos(10000.0)) / 1000},
        {"(1 - cos(x))/x^2, 0, 1", [](double x) { return (1 - std::cos(x)) / (x * x); }, 0, 1,
         0.48638534355934},
        {"1/sqrt(sin(x)), 0, pi", [](double x) { return 1 / std::sqrt(std::sin(x)); }, 0, kPi,
         5.2441151085842},
        {"1/sqrt(cos(x)), 0, pi/2", [](double x) { return 1 / std::sqrt(std::cos(x)); }, 0, kPi / 2,
         2.6220575542921198},
    };
    for (const Known& integral : hard) {
        INFO("∫(" << integral.text << ")");
        const auto found = integrate(integral.f, integral.from, integral.to);
        if (found) {
            CHECK(difference(found->value, integral.value) < 1e-11);
        } else {
            CHECK(found.error() == kInaccurate);
        }
    }
    // 1/(x ln(x)) is infinite at 0, but so slowly that it cannot be seen: it is refused anyway.
    const auto slow = integrate([](double x) { return 1 / (x * std::log(x)); }, 0, 0.5);
    REQUIRE_FALSE(slow.has_value());
    CHECK((slow.error() == kInaccurate || slow.error() == kInfinite));
    // With too few values of the curve allowed, an integral that waves fast cannot be done.
    const auto fast = integrate([](double x) { return std::sin(100 * x); }, 0, 10, "x", 20'000);
    REQUIRE_FALSE(fast.has_value());
    CHECK(fast.error() == kInaccurate);
}

// People write a large number where a textbook has ∞. The bell is then a tiny part of the range:
// its integral is right or refused, but never wrong.
TEST_CASE("Integral: a large number in place of infinity") {
    const auto bell = [](double x) { return std::exp(-(x - 7.3) * (x - 7.3)); };
    for (const double far : {1e2, 1e4, 1e6, 1e9, 1e12}) {
        INFO("from " << -far << " to " << far);
        const auto value = integrate(bell, -far, far);
        if (value) {
            CHECK(difference(value->value, std::sqrt(kPi)) < 1e-11);
        } else {
            CHECK(far > 1e6);
            CHECK(value.error() == kInaccurate);
        }
    }
}

TEST_CASE("Integral: the area between the curve and the x axis") {
    const auto area_of = [](const Integrand& f, double from, double to) {
        const auto found = integrate(f, from, to);
        REQUIRE(found.has_value());
        return *found;
    };
    // Above the axis, the area is the value.
    const IntegralValue square = area_of([](double x) { return x * x; }, 0, 1);
    CHECK(std::fabs(square.area - 1.0 / 3) < 1e-15);
    CHECK_FALSE(square.below);
    // Below it, the area counts too: sin from 0 to 2pi is 0, but its area is 4.
    const IntegralValue sine = area_of([](double x) { return std::sin(x); }, 0, 2 * kPi);
    CHECK(std::fabs(sine.value) < 1e-15);
    CHECK(std::fabs(sine.area - 4) < 1e-14);
    CHECK(sine.below);
    const IntegralValue cube = area_of([](double x) { return x * x * x; }, -1, 1);
    CHECK(std::fabs(cube.area - 0.5) < 1e-15);
    CHECK(cube.below);
    const IntegralValue log = area_of([](double x) { return std::log(x); }, 0, 1);
    CHECK(std::fabs(log.area - 1) < 1e-14);
    CHECK(log.below);
    // From right to left, the value is negative, but the area is not.
    const IntegralValue back = area_of([](double x) { return x; }, 1, 0);
    CHECK(std::fabs(back.value + 0.5) < 1e-15);
    CHECK(back.area == -back.value);
    CHECK_FALSE(back.below);
    // It can cross the axis many times: |sin(100x)| from 0 to 10 has 318 arches.
    const IntegralValue waves = area_of([](double x) { return std::sin(100 * x); }, 0, 10);
    CHECK(std::fabs(waves.area - (6.36 + waves.value)) < 1e-11);
    // But if it crosses too often to find each crossing, the area is not known.
    const IntegralValue fast = area_of([](double x) { return std::sin(400 * x); }, 0, 10);
    CHECK(std::isnan(fast.area));
    // A curve that is 0 everywhere
    const IntegralValue zero = area_of([](double) { return 0.0; }, 0, 1);
    CHECK(zero.value == 0);
    CHECK(zero.area == 0);
    // No value anywhere
    const auto none = integrate([](double) { return kNoValue; }, 0, 1);
    REQUIRE_FALSE(none.has_value());
    CHECK(none.error() == "There is no value at x = 0, so this integral cannot be calculated");
}
