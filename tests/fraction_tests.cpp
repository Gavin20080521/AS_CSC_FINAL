// Tests for >Frac (step 11): which fraction find_fraction finds, within the limits of choices
// A1 and B1, and how a line that ends with >Frac shows its result.

#include <catch2/catch_test_macros.hpp>
#include <cfloat>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <format>
#include <limits>
#include <numbers>
#include <numeric>
#include <optional>
#include <random>
#include <string>
#include <vector>

#include "calc/expr/display.hpp"
#include "calc/expr/fraction.hpp"
#include "seed.hpp"

using namespace calc::expr;

namespace {

// What find_fraction finds for `value`, as "numerator/denominator", or "none".
std::string fraction_of(double value) {
    const std::optional<Fraction> fraction = find_fraction(value);
    if (!fraction) return "none";
    return std::format("{}/{}", fraction->numerator, fraction->denominator);
}

// The same, found the slow way: try every denominator from 1 up, each with the nearest
// numerator, and take the first fraction that is close enough. At most one fraction within the
// limits is that close, and the first denominator that gives it is the one in lowest terms.
std::string by_trying_every_denominator(double value) {
    if (value == 0) return "0/1";
    const double target = std::fabs(value);
    for (std::int64_t denominator = 1; denominator <= kMaxDenominator; ++denominator) {
        const double numerator = std::round(target * static_cast<double>(denominator));
        // The nearest numerator only grows with the denominator.
        if (numerator > static_cast<double>(kMaxNumerator)) break;
        const double distance = std::fabs(target - numerator / static_cast<double>(denominator));
        if (distance <= kFractionTolerance * target) {
            return std::format("{}{}/{}", value < 0 ? "-" : "",
                               static_cast<std::int64_t>(numerator), denominator);
        }
    }
    return "none";
}

}  // namespace

TEST_CASE("Fraction: the examples of U11.1 and U11.2") {
    CHECK(fraction_of(0.75) == "3/4");
    CHECK(fraction_of(1.0 / 3 + 1.0 / 6) == "1/2");
    CHECK(fraction_of(0.1 + 0.2) == "3/10");  // 0.30000000000000004, 1.5e-16 away from 3/10
    CHECK(fraction_of(-1.25) == "-5/4");
    CHECK(fraction_of(2) == "2/1");
    CHECK(fraction_of(1.0 / 97) == "1/97");
    CHECK(fraction_of(1.0 / 997) == "1/997");
    CHECK(fraction_of(1.0 / 9973) == "1/9973");
    CHECK(fraction_of(1.0 / 10007) == "none");  // the denominator would be too big
    // 355/113 is the closest fraction to pi with a denominator up to 9999, and still 2.7e-7
    // away from it.
    CHECK(fraction_of(std::numbers::pi) == "none");
}

TEST_CASE("Fraction: zero, signs, whole numbers and lowest terms") {
    CHECK(fraction_of(0) == "0/1");
    CHECK(fraction_of(-0.0) == "0/1");
    CHECK(fraction_of(-0.75) == "-3/4");
    CHECK(fraction_of(-7) == "-7/1");
    CHECK(fraction_of(4.35 * 100) == "435/1");  // 434.99999999999994
    CHECK(fraction_of(0.5) == "1/2");
    CHECK(fraction_of(6.0 / 8) == "3/4");
    CHECK(fraction_of(1.5) == "3/2");
    CHECK(fraction_of(0.1234) == "617/5000");
    CHECK(fraction_of(1.0 / 3 + 100) == "301/3");
    CHECK(fraction_of(std::sin(std::numbers::pi / 6)) == "1/2");  // 0.49999999999999994
    CHECK(fraction_of(std::sqrt(2.0)) == "none");
    CHECK(fraction_of(std::numbers::e) == "none");
}

TEST_CASE("Fraction: at most 6 digits over 4 (choice A1)") {
    CHECK(fraction_of(999999) == "999999/1");
    CHECK(fraction_of(-999999) == "-999999/1");
    CHECK(fraction_of(1000000) == "none");
    CHECK(fraction_of(1.0 / 9999) == "1/9999");
    CHECK(fraction_of(0.0001) == "none");  // 1/10000
    CHECK(fraction_of(999999.0 / 9998) == "999999/9998");
    CHECK(fraction_of(999998.0 / 9999) == "999998/9999");
    CHECK(fraction_of(1000003.0 / 9999) == "none");  // in lowest terms, 7 digits over 4
    CHECK(fraction_of(1000000.0 / 3) == "none");     // 333333.33333333331
    CHECK(fraction_of(1e9 + 1.0 / 3) == "none");     // 3000000001/3
    CHECK(fraction_of(1234.5678) == "none");         // 6172839/5000
    CHECK(fraction_of(1e-300) == "none");
    CHECK(fraction_of(std::numeric_limits<double>::denorm_min()) == "none");
    CHECK(fraction_of(DBL_MAX) == "none");
    // Not reached, since results are always finite (N1), but not a fraction either.
    CHECK(fraction_of(std::numeric_limits<double>::infinity()) == "none");
    CHECK(fraction_of(std::numeric_limits<double>::quiet_NaN()) == "none");
}

TEST_CASE("Fraction: within 1e-14 of the value (choice B1)") {
    const double third = 1.0 / 3;
    CHECK(fraction_of(third * (1 + 0.9e-14)) == "1/3");
    CHECK(fraction_of(third * (1 + 1.1e-14)) == "none");
    CHECK(fraction_of(-third * (1 - 0.9e-14)) == "-1/3");
    CHECK(fraction_of(-third * (1 - 1.1e-14)) == "none");
    // So the rounding errors of a few steps are fine, but not those of a cancellation, which
    // keeps only the digits that 1/3 has after the point in 100.33333333333333.
    CHECK(fraction_of(1.0 / 3 + 100 - 100) == "none");  // 0.3333333333333286, 1.4e-14 away
    // A typed decimal with too many digits for a fraction within the limits is not one.
    CHECK(fraction_of(0.333333333333) == "none");
    // With 1e-12 and a numerator of up to 10 digits, this would be 1980127/7329 (step 11).
    CHECK(fraction_of(std::numbers::pi * 86) == "none");
}

TEST_CASE("Fraction: every fraction within the limits is found, after rounding errors") {
    // Random fractions p/q, the same every run, each moved a few steps from the nearest
    // double, as a calculation with a few rounding errors could leave it.
    std::mt19937_64 random(test_seed(20261212));
    std::uniform_int_distribution<std::int64_t> numerators(-kMaxNumerator, kMaxNumerator);
    std::uniform_int_distribution<std::int64_t> denominators(1, kMaxDenominator);
    std::uniform_int_distribution<int> steps(-8, 8);
    std::vector<std::string> missed;  // the first few, for the report
    for (int i = 0; i < 100'000; ++i) {
        const std::int64_t p = numerators(random);
        const std::int64_t q = denominators(random);
        if (p == 0) continue;
        double value = static_cast<double>(p) / static_cast<double>(q);
        const int step = steps(random);
        for (int s = 0; s < std::abs(step); ++s) {
            value = std::nextafter(value, step > 0 ? DBL_MAX : -DBL_MAX);
        }
        const std::int64_t divisor = std::gcd(p, q);
        const std::string expected = std::format("{}/{}", p / divisor, q / divisor);
        if (fraction_of(value) != expected && missed.size() < 5) {
            missed.push_back(
                std::format("{}/{} moved {} steps: {}", p, q, step, fraction_of(value)));
        }
    }
    CHECK(missed == std::vector<std::string>{});
}

TEST_CASE("Fraction: the same answer as trying every denominator") {
    std::vector<std::string> different;  // the first few, for the report
    std::size_t fractions = 0;
    auto compare = [&](double value) {
        const std::string found = fraction_of(value);
        const std::string expected = by_trying_every_denominator(value);
        if (found != expected && different.size() < 5) {
            different.push_back(std::format("{}: {} instead of {}", value, found, expected));
        }
        if (found != "none") ++fractions;
    };
    // Numbers of every size from 1e-5 to 1e7, the same every run. Most are not near any
    // fraction; the typed decimals among them, with 1 to 4 decimals, are.
    std::mt19937_64 random(test_seed(20261212));
    std::uniform_real_distribution<double> exponent(-5, 7);
    std::uniform_int_distribution<int> decimals(1, 4);
    for (int i = 0; i < 3'000; ++i) {
        double value = std::pow(10.0, exponent(random));
        if (i % 3 == 0) {
            const double scale = std::pow(10.0, decimals(random));
            value = std::round(value * scale) / scale;
        }
        compare(i % 2 == 0 ? value : -value);
    }
    // Results that a calculation could give: whole numbers for perfect squares and cubes,
    // and otherwise not fractions.
    for (int n = 2; n <= 1'000; ++n) {
        const double x = n;
        for (const double value : {std::sqrt(x), std::cbrt(x), std::log(x), std::sin(x),
                                   std::numbers::pi * x, std::exp(x / 100)}) {
            compare(value);
        }
    }
    CHECK(different == std::vector<std::string>{});
    CHECK(fractions > 300);  // the typed decimals, squares and cubes: about 700 of them
}

TEST_CASE("Fraction: how it is written") {
    CHECK(format_fraction({3, 4}) == "3/4");
    CHECK(format_fraction({-5, 4}) == "-5/4");
    CHECK(format_fraction({2, 1}) == "2");
    CHECK(format_fraction({-7, 1}) == "-7");
    CHECK(format_fraction({0, 1}) == "0");
    CHECK(format_fraction({999999, 9998}) == "999999/9998");
}

TEST_CASE("Fraction: what a line that ends with >Frac shows, in every display mode") {
    const DisplayMode normal{};
    const DisplayMode fix2{Notation::Normal, 2};
    const DisplayMode sci{Notation::Scientific, std::nullopt};
    const DisplayMode eng0{Notation::Engineering, 0};
    for (const DisplayMode mode : {normal, fix2, sci, eng0}) {
        // A fraction looks the same in every mode, a whole number too.
        CHECK(format_as_fraction(0.75, mode) == "3/4");
        CHECK(format_as_fraction(-1.25, mode) == "-5/4");
        CHECK(format_as_fraction(2, mode) == "2");
        CHECK(format_as_fraction(0, mode) == "0");
        // With no fraction, the number is shown as usual in the mode, as on a TI-84.
        for (const double value : {std::numbers::pi, 1.0 / 10007, 1e6}) {
            CHECK(format_as_fraction(value, mode) == format_for_display(value, mode));
        }
    }
    CHECK(format_as_fraction(std::numbers::pi) == "3.141592654");
    CHECK(format_as_fraction(1.0 / 10007) == "9.993004897e-5");
    CHECK(format_as_fraction(std::numbers::pi, fix2) == "3.14");
    CHECK(format_as_fraction(1e6, sci) == "1e6");
}

TEST_CASE("Fraction: the lines in the history that end with >Frac") {
    CHECK(ends_with_to_fraction("0.75>Frac"));
    CHECK(ends_with_to_fraction("1/3->A>Frac"));
    CHECK(ends_with_to_fraction("Ans>Frac"));
    CHECK(ends_with_to_fraction("1/3+1/6 >Frac \t"));
    CHECK(ends_with_to_fraction("0.75►Frac"));  // step 13
    CHECK(ends_with_to_fraction("1÷3→A►Frac"));
    CHECK_FALSE(ends_with_to_fraction("0.75"));
    CHECK_FALSE(ends_with_to_fraction("Ans*4"));
    CHECK_FALSE(ends_with_to_fraction("0.75>frac"));
    CHECK_FALSE(ends_with_to_fraction("Frac"));
    CHECK_FALSE(ends_with_to_fraction(""));
    CHECK_FALSE(ends_with_to_fraction(" \t "));
}
