// Tests for what numbers have in common: sums, means, deviations, quartiles, and the numbers behind
// histograms and box plots (libs/stats). The expected values are exact: they were calculated with
// fractions.

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <cmath>
#include <cstddef>
#include <limits>
#include <optional>
#include <random>
#include <vector>

#include "calc/stats/summary.hpp"
#include "seed.hpp"

using namespace calc::stats;
using Catch::Matchers::WithinRel;

namespace {

using Numbers = std::vector<double>;

const Numbers kScores{72, 85, 64, 91, 77, 58, 69, 83, 75, 31, 88, 70,
                      66, 79, 74, 97, 61, 81, 73, 68, 76, 63, 78, 71};

// 1, 2, …, n
Numbers up_to(int n) {
    Numbers numbers;
    for (int i = 1; i <= n; ++i) numbers.push_back(i);
    return numbers;
}

// Q1, the median and Q3
Numbers middle(const Numbers& numbers, const Numbers& counts = {}) {
    const auto found = quartiles(numbers, counts);
    if (!found) return {};
    return {found->lower, found->median, found->upper};
}

double deviation(const Numbers& numbers, Of of) {
    return std::sqrt(variance(numbers, {}, of).value_or(-1));
}

}  // namespace

TEST_CASE("Summary: a sum has all of its digits") {
    CHECK(sum(Numbers(10, 0.1)) == 1);
    CHECK(sum(Numbers{1e15, 1, -1e15}) == 1);
    CHECK(sum(Numbers{1, 1e30, 1, -1e30}) == 2);
    CHECK(sum(Numbers{}) == 0);
    CHECK(sum(kScores) == 1750);
    CHECK(sum(Numbers{0.1, 0.2}, Numbers{3, 4}) == 1.1);
    CHECK(sum(Numbers{1e308, 1e308}) == std::numeric_limits<double>::infinity());
    CHECK(product(Numbers{}) == 1);
    CHECK(product(Numbers{3, 5, 8, 13}) == 1560);
    CHECK(product(Numbers{0.1, 10, 0.1, 10}) == 1);
    CHECK(product(Numbers{1e-200, 1e-200}) == 0);
    CHECK(product(Numbers{1e-300, 1e300, 5}) == 5);
}

TEST_CASE("Summary: the mean, and the deviations of a sample and of a population") {
    CHECK_THAT(*mean(kScores), WithinRel(72.91666666666667, 1e-15));
    CHECK_THAT(*variance(kScores, {}, Of::Sample), WithinRel(171.3840579710145, 1e-15));
    CHECK_THAT(*variance(kScores, {}, Of::Population), WithinRel(164.24305555555554, 1e-15));
    CHECK_THAT(deviation(kScores, Of::Sample), WithinRel(13.091373418057193, 1e-15));
    CHECK_THAT(deviation(kScores, Of::Population), WithinRel(12.815734686531068, 1e-15));
    // Far from 0, and next to 0
    const Numbers far{1000000004, 1000000007, 1000000013, 1000000016};
    CHECK(*mean(far) == 1000000010);
    CHECK(*variance(far, {}, Of::Sample) == 30);
    CHECK(*variance(far, {}, Of::Population) == 22.5);
    CHECK_THAT(deviation({1.5e-19, 1.7e-19, 1.6e-19}, Of::Sample), WithinRel(1e-20, 1e-14));
    // One number has no deviation as a sample, and the same numbers have the deviation 0.
    CHECK(*mean(Numbers{7}) == 7);
    CHECK(!variance(Numbers{7}, {}, Of::Sample));
    CHECK(*variance(Numbers{7}, {}, Of::Population) == 0);
    CHECK(*variance(Numbers{0.1 + 0.2, 0.3, 0.3}, {}, Of::Sample) == 0);
    CHECK(!mean(Numbers{}));
    CHECK(!variance(Numbers{}, {}, Of::Population));
    // The mean of numbers that cannot be added up
    CHECK(*mean(Numbers{1e308, -1e308, 1e308, -1e308}) == 0);
}

// 1 to 7 is the example of the rules: without the number in the middle, each half has three.
TEST_CASE("Summary: quartiles as a TI-84 finds them") {
    CHECK(middle(up_to(7)) == Numbers{2, 4, 6});
    CHECK(middle(up_to(8)) == Numbers{2.5, 4.5, 6.5});
    CHECK(middle(up_to(9)) == Numbers{2.5, 5, 7.5});
    CHECK(middle(up_to(10)) == Numbers{3, 5.5, 8});
    CHECK(middle({5, 1, 3}) == Numbers{1, 3, 5});
    CHECK(middle({9, 4}) == Numbers{4, 6.5, 9});
    CHECK(middle({4}) == Numbers{4, 4, 4});
    CHECK(middle({}).empty());
    CHECK(middle(kScores) == Numbers{67, 73.5, 80});
    CHECK(quartiles(kScores)->least == 31);
    CHECK(quartiles(kScores)->greatest == 97);
    CHECK(middle({1, 2, 3, 4}, {4, 9, 6, 1}) == Numbers{2, 2, 3});
    CHECK(middle({1, 2, 3}, {0, 5, 0}) == Numbers{2, 2, 2});
    CHECK(middle({1, 2}, {0, 0}).empty());
    CHECK(middle({1e308, 1.5e308}) == Numbers{1e308, 1.25e308, 1.5e308});
}

TEST_CASE("Summary: what is there most often") {
    CHECK(modes(Numbers{3, 1, 3, 2}) == Numbers{3});
    CHECK(modes(Numbers{3, 1, 3, 2, 1}) == Numbers{1, 3});
    CHECK(modes(Numbers{2, 1}) == Numbers{1, 2});
    CHECK(modes(Numbers{1, 2, 3}, Numbers{4, 9, 6}) == Numbers{2});
    CHECK(modes(Numbers{0.3, 0.1 + 0.2, 5}).size() == 1);
    CHECK(modes(Numbers{}).empty());
}

// Frequencies mean the same as writing a number that often.
TEST_CASE("Summary: a frequency counts a number more than once") {
    std::mt19937 random(test_seed(1));
    std::uniform_int_distribution<int> any(-20, 20);
    std::uniform_int_distribution<int> often(0, 4);
    std::uniform_int_distribution<int> length(1, 30);
    for (int round = 0; round < 400; ++round) {
        Numbers numbers;
        Numbers counts;
        Numbers all;
        for (int i = length(random); i > 0; --i) {
            numbers.push_back(any(random) / 4.0);
            counts.push_back(often(random));
            for (int k = 0; k < counts.back(); ++k) all.push_back(numbers.back());
        }
        REQUIRE(count(numbers, counts) == static_cast<double>(all.size()));
        REQUIRE(sum(numbers, counts) == sum(all));
        REQUIRE(mean(numbers, counts) == mean(all));
        REQUIRE(middle(numbers, counts) == middle(all));
        REQUIRE(modes(numbers, counts) == modes(all));
        for (const Of of : {Of::Sample, Of::Population}) {
            const auto a = variance(numbers, counts, of);
            const auto b = variance(all, {}, of);
            REQUIRE(a.has_value() == b.has_value());
            if (a) REQUIRE(std::fabs(*a - *b) <= 1e-14 * *b);
        }
        const auto bars = histogram(numbers, counts, 0.5);
        const auto same = histogram(all, {}, 0.5);
        REQUIRE(bars.has_value() == same.has_value());
        if (bars) REQUIRE((bars->first == same->first && bars->bars == same->bars));
        const auto box = box_plot(numbers, counts);
        const auto same_box = box_plot(all);
        REQUIRE(box.has_value() == same_box.has_value());
        if (!box) continue;
        REQUIRE((box->from == same_box->from && box->to == same_box->to));
        REQUIRE(box->outliers == same_box->outliers);
        REQUIRE(good_width(numbers, counts) == good_width(all));
    }
}

TEST_CASE("Histogram: a number on the border of two bars is in the right one") {
    const auto scores = histogram(kScores, {}, 5);
    REQUIRE(scores);
    CHECK(scores->first == 6);
    CHECK(scores->bars == Numbers{1, 0, 0, 0, 0, 1, 3, 3, 5, 5, 2, 2, 1, 1});
    // 0.3 / 0.1 is a little less than 3 for a computer, and 0.7 / 0.1 too.
    const auto tenths = histogram(Numbers{0.1, 0.3, 0.7, 0.75}, {}, 0.1);
    REQUIRE(tenths);
    CHECK(tenths->first == 1);
    CHECK(tenths->bars == Numbers{1, 0, 1, 0, 0, 0, 2});
    // But a number of many digits next to a border stays where it is.
    const auto light = histogram(Numbers{299792458.0998, 299792458.1, 299792458.1002}, {}, 0.1);
    REQUIRE(light);
    CHECK(light->bars == Numbers{1, 2});
    const auto negative = histogram(Numbers{-5, -0.1, 0, 5}, {}, 5);
    REQUIRE(negative);
    CHECK(negative->first == -1);
    CHECK(negative->bars == Numbers{2, 1, 1});
    CHECK(histogram(Numbers{4}, {}, 2)->bars == Numbers{1});
    CHECK(!histogram(Numbers{}, {}, 2));
    CHECK(histogram(Numbers{0, 999}, {}, 1)->bars.size() == kMaxBars);
    CHECK(!histogram(Numbers{0, 1000}, {}, 1));
    CHECK(!histogram(Numbers{-1e308, 1e308}, {}, 1e-300));
}

TEST_CASE("Histogram: a good width is 1, 2 or 5, or one of them times a power of ten") {
    CHECK(good_width(kScores) == 5);
    CHECK(good_width(Numbers{1, 3.1, 4.9, 7.2, 9.1, 10.8}) == 2);
    CHECK(good_width(up_to(6)) == 1);
    CHECK(good_width(Numbers{0, 1, 0, 1, 1}) == 1);  // not 0.2
    CHECK(good_width(Numbers{0.1, 0.12, 0.17, 0.19}) == 0.02);
    CHECK(good_width(Numbers{7, 7, 7}) == 1);
    CHECK(good_width(Numbers{}) == 1);
    std::mt19937 random(test_seed(2));
    std::uniform_real_distribution<double> power(-20, 20);
    std::normal_distribution<double> any(3, 1);
    std::uniform_int_distribution<int> length(2, 200);
    for (int round = 0; round < 500; ++round) {
        const double scale = std::pow(10, power(random));
        Numbers numbers;
        for (int i = length(random); i > 0; --i) numbers.push_back(any(random) * scale);
        const double width = good_width(numbers);
        const double digits = width / std::pow(10, std::floor(std::log10(width) + 1e-9));
        REQUIRE(std::ranges::any_of(Numbers{1, 2, 5},
                                    [&](double nice) { return std::fabs(digits - nice) < 1e-9; }));
        const auto bars = histogram(numbers, {}, width);
        REQUIRE(bars);
        REQUIRE(bars->bars.size() >= 3);
        REQUIRE(bars->bars.size() <= 50);
        // Each number is in its bar.
        REQUIRE(sum(bars->bars) == static_cast<double>(numbers.size()));
        for (std::size_t i = 0; i < bars->bars.size(); ++i) {
            const double from = (bars->first + static_cast<double>(i)) * width;
            const auto inside = std::ranges::count_if(
                numbers, [&](double x) { return x >= from && x < from + width; });
            REQUIRE(std::fabs(static_cast<double>(inside) - bars->bars[i]) <= 0);
        }
    }
}

TEST_CASE("Box plot: numbers more than 1.5 boxes away are points") {
    const auto scores = box_plot(kScores);
    REQUIRE(scores);
    CHECK(scores->from == 58);
    CHECK(scores->to == 97);
    CHECK(scores->outliers == Numbers{31});
    // The box goes from 2 to 6, so 12 is exactly 1.5 of it away.
    const auto near = box_plot(Numbers{1, 2, 3, 4, 5, 6, 12});
    REQUIRE(near);
    CHECK(near->to == 12);
    CHECK(near->outliers.empty());
    const auto far = box_plot(Numbers{1, 2, 3, 4, 5, 6, 12.01});
    REQUIRE(far);
    CHECK(far->to == 6);
    CHECK(far->outliers == Numbers{12.01});
    // The same with decimals: 0.6 + 1.5 · 0.4 is 1.2000000000000002 or so.
    CHECK(box_plot(Numbers{0.1, 0.2, 0.3, 0.4, 0.5, 0.6, 1.2})->outliers.empty());
    // Two points at the same place are one.
    CHECK(box_plot(Numbers{1, 2, 2, 2, 2, 2, 3, 3})->outliers.empty() == false);
    CHECK(box_plot(Numbers{0, 5, 5, 5, 5, 5, 5, 5, 9, 9})->outliers == Numbers{0, 9});
    const auto one = box_plot(Numbers{4});
    REQUIRE(one);
    CHECK((one->from == 4 && one->to == 4 && one->outliers.empty()));
    CHECK(!box_plot(Numbers{}));
}
