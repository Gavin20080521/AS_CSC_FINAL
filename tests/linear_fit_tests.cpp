// Tests for the line that fits points best (libs/stats), which step 22 of the Mac app will use.

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <cmath>
#include <limits>
#include <vector>

#include "calc/stats/linear_fit.hpp"

using calc::stats::FitError;
using calc::stats::FittedLine;
using calc::stats::linear_fit;
using calc::stats::Sample;
using Catch::Matchers::WithinAbs;
using Catch::Matchers::WithinRel;

namespace {

using Samples = std::vector<Sample>;

constexpr double kMax = std::numeric_limits<double>::max();
constexpr double kTiny = std::numeric_limits<double>::denorm_min();

FittedLine fit(const Samples& samples) {
    const auto line = linear_fit(samples);
    REQUIRE(line.has_value());
    return *line;
}

FitError error(const Samples& samples) {
    const auto line = linear_fit(samples);
    REQUIRE_FALSE(line.has_value());
    return line.error();
}

}  // namespace

TEST_CASE("Linear fit: the line that fits best") {
    const FittedLine through_two = fit({{3, -5}, {-1, 3}});
    CHECK(through_two.slope == -2);
    CHECK(through_two.intercept == 1);
    // y = x/2 + 7/6 misses these by -1/6, 1/3 and -1/6.
    const FittedLine near_three = fit({{0, 1}, {1, 2}, {2, 2}});
    CHECK_THAT(near_three.slope, WithinAbs(0.5, 1e-14));
    CHECK_THAT(near_three.intercept, WithinAbs(7.0 / 6, 1e-14));
    // Each sample counts, also at an x that is there already.
    const FittedLine repeated = fit({{2, 7}, {0, 1}, {0, 3}, {2, 5}, {0, 2}});
    CHECK_THAT(repeated.slope, WithinAbs(2, 1e-14));
    CHECK_THAT(repeated.intercept, WithinAbs(2, 1e-14));
    const FittedLine flat = fit({{1, kMax}, {2, kMax}});
    CHECK(flat.slope == 0);
    CHECK(flat.intercept == kMax);
}

TEST_CASE("Linear fit: the reference data set Norris of NIST") {
    // https://www.itl.nist.gov/div898/strd/lls/data/Norris.shtml, with its certified results
    const Samples norris = {
        {0.2, 0.1},     {337.4, 338.8}, {118.2, 118.1}, {884.6, 888.0}, {10.1, 9.2},
        {226.5, 228.1}, {666.3, 668.5}, {996.3, 998.5}, {448.6, 449.1}, {777.0, 778.9},
        {558.2, 559.2}, {0.4, 0.3},     {0.6, 0.1},     {775.5, 778.1}, {666.9, 668.8},
        {338.0, 339.3}, {447.5, 448.9}, {11.6, 10.8},   {556.0, 557.7}, {228.1, 228.3},
        {995.8, 998.0}, {887.6, 888.8}, {120.2, 119.6}, {0.3, 0.3},     {0.3, 0.6},
        {556.8, 557.6}, {339.1, 339.3}, {887.2, 888.0}, {999.0, 998.5}, {779.0, 778.9},
        {11.1, 10.2},   {118.3, 117.6}, {229.2, 228.9}, {669.1, 668.4}, {448.9, 449.2},
        {0.5, 0.2},
    };
    const FittedLine line = fit(norris);
    CHECK_THAT(line.slope, WithinRel(1.00211681802045, 1e-14));
    CHECK_THAT(line.intercept, WithinRel(-0.262323073774029, 1e-12));
}

TEST_CASE("Linear fit: samples without a line") {
    CHECK(error({}) == FitError::TooFewSamples);
    CHECK(error({{1, 1}}) == FitError::TooFewSamples);
    CHECK(error({{1, 1}, {1, 1}}) == FitError::SameX);
    CHECK(error({{-0.0, 2}, {0, 4}, {0, 0}}) == FitError::SameX);
    CHECK(error({{0, 0}, {kTiny, 1}}) == FitError::OutOfRange);     // too steep
    CHECK(error({{0, 0}, {kMax, kTiny}}) == FitError::OutOfRange);  // too flat
    CHECK(error({{1, kMax}, {2, 0}}) == FitError::OutOfRange);      // 2·kMax at x = 0
    constexpr double kInfinity = std::numeric_limits<double>::infinity();
    for (const double bad : {kInfinity, -kInfinity, std::numeric_limits<double>::quiet_NaN()}) {
        INFO(bad);
        CHECK(error({{bad, 1}, {1, 1}}) == FitError::NotFinite);
        CHECK(error({{0, 0}, {1, bad}, {2, 2}}) == FitError::NotFinite);
        CHECK(error({{1, 0}, {1, 1}, {bad, 2}}) == FitError::NotFinite);
        CHECK(error({{1, 0}, {1, 1}, {1, bad}}) == FitError::NotFinite);
    }
}

TEST_CASE("Linear fit: numbers of any size, and x that are almost the same") {
    const FittedLine extremes = fit({{-kMax, -kMax}, {0, 0}, {kMax, kMax}});
    CHECK(extremes.slope == 1);
    CHECK(extremes.intercept == 0);
    const FittedLine smallest =
        fit({{kTiny, 2 * kTiny}, {2 * kTiny, 4 * kTiny}, {3 * kTiny, 6 * kTiny}});
    CHECK(smallest.slope == 2);
    CHECK(smallest.intercept == 0);
    CHECK_THAT(fit({{-1e200, -1e-100}, {0, 0}, {1e200, 1e-100}}).slope, WithinRel(1e-300, 1e-14));
    // slope·1.25 is too large for a double, and the intercept is not.
    const FittedLine steep = fit({{0.25, -kMax}, {1.25, kMax}, {2.25, kMax}});
    CHECK_THAT(steep.slope, WithinRel(kMax, 1e-14));
    CHECK_THAT(steep.intercept, WithinRel(-11.0 / 12 * kMax, 1e-14));

    const double next = std::nextafter(1.0, 2.0);
    const FittedLine neighbors = fit({{1, 0}, {next, next - 1}});
    CHECK(neighbors.slope == 1);
    CHECK(neighbors.intercept == -1);
    // The same on both sides of a large x: any slope but 0 would move the intercept far away.
    const double center = 1e15;
    const FittedLine balanced =
        fit({{center - 2, 4}, {center - 1, 1}, {center, 0}, {center + 1, 1}, {center + 2, 4}});
    CHECK(balanced.slope == 0);
    CHECK(balanced.intercept == 2);
    Samples far;
    for (int i = 0; i <= 10000; ++i) {
        const double x = 1e12 + i * 0.125;
        far.push_back({x, 3 * x - 7});
    }
    for (int order = 0; order < 2; ++order) {
        const FittedLine line = fit(far);
        CHECK_THAT(line.slope, WithinAbs(3, 1e-14));
        CHECK_THAT(line.intercept, WithinAbs(-7, 0.001));
        std::ranges::reverse(far);
    }
}
