// Tests for the probabilities of the nine distributions (libs/stats).

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <cmath>
#include <cstddef>
#include <limits>
#include <vector>

#include "calc/stats/distribution.hpp"

using calc::stats::crossing;
using calc::stats::density;
using calc::stats::Distribution;
using calc::stats::good_view;
using calc::stats::is_discrete;
using calc::stats::make_distribution;
using calc::stats::mean;
using calc::stats::Parts;
using calc::stats::probability;
using calc::stats::quantile;
using calc::stats::Range;
using calc::stats::up_to;
using calc::stats::variance;
using calc::stats::View;
using Catch::Matchers::WithinAbs;
using Catch::Matchers::WithinRel;
using enum calc::stats::DistributionKind;

namespace {

constexpr double kInfinity = std::numeric_limits<double>::infinity();

// One of each kind, and those whose curves start from infinity
const std::vector<Distribution> kMany{
    {Normal, 100, 15},    {Normal, -2, 0.01},  {Student, 1},        {Student, 9},
    {Student, 2.5},       {ChiSquared, 1},     {ChiSquared, 2},     {ChiSquared, 7.5},
    {ChiSquared, 300},    {Fisher, 1, 4},      {Fisher, 2, 10},     {Fisher, 12, 7},
    {Uniform, 0, 3},      {Exponential, 0.25}, {Binomial, 10, .25}, {Binomial, 400, .5},
    {Geometric, 1.0 / 6}, {Geometric, 1},      {Poisson, 0.2},      {Poisson, 60},
};

void check(const Distribution& d, double x, double below, double above) {
    INFO("kind " << static_cast<int>(d.kind) << " with " << d.first << ", " << d.second << " up to "
                 << x);
    const Parts parts = up_to(d, x);
    CHECK_THAT(parts.inside, WithinRel(below, 2e-13));
    CHECK_THAT(parts.outside, WithinRel(above, 2e-13));
}

}  // namespace

TEST_CASE("Distribution: probabilities have all of their digits") {
    struct Case {
        Distribution distribution;
        double x;
        double below;
        double above;
        double height;
    };
    // Calculated with 420 digits from series whose terms are all positive
    const std::vector<Case> cases{
        {{Normal, 100, 15},
         115,
         8.41344746068542926e-01,
         1.58655253931457046e-01,
         1.61313816346095561e-02},
        {{Normal, 100, 15},
         120,
         9.08788780274132124e-01,
         9.12112197258678759e-02,
         1.09340049783995738e-02},
        {{Normal, 0, 1}, -37, 5.72557122252457710e-300, 1, 2.12000655152460556e-298},
        {{Normal, 0, 1},
         1.96,
         9.75002104851779516e-01,
         2.49978951482204351e-02,
         5.84409443334514625e-02},
        {{Normal, 0, 1},
         0.001,
         5.00398942213911013e-01,
         4.99601057786088931e-01,
         3.98942080930342335e-01},
        {{Binomial, 10, 0.25},
         3,
         7.75875091552734375e-01,
         2.24124908447265625e-01,
         2.50282287597656250e-01},
        {{Binomial, 10, 0.25},
         9,
         9.99999046325683594e-01,
         9.53674316406250000e-07,
         2.86102294921875000e-05},
        {{Binomial, 1000, 0.5},
         400,
         1.36423207803300919e-10,
         9.99999999863576794e-01,
         4.63390807404973420e-11},
        {{Binomial, 1000, 0.001},
         0,
         3.67695424770964063e-01,
         6.32304575229035937e-01,
         3.67695424770964063e-01},
        {{Binomial, 5000, 0.3},
         1600,
         9.98980487662603833e-01,
         1.01951233739618410e-03,
         1.09558147260838896e-04},
        {{Binomial, 1, 0.3}, 0, 0.7, 0.3, 0.7},
        {{Geometric, 1.0 / 6},
         1,
         1.66666666666666657e-01,
         8.33333333333333370e-01,
         1.66666666666666657e-01},
        {{Geometric, 1.0 / 6},
         10,
         8.38494417110154266e-01,
         1.61505582889845734e-01,
         3.23011165779691425e-02},
        {{Geometric, 0.001},
         5000,
         9.93278888040134422e-01,
         6.72111195986561678e-03,
         6.72783979966528280e-06},
        {{Poisson, 2.5},
         4,
         8.91178018914151271e-01,
         1.08821981085848757e-01,
         1.33601885781085283e-01},
        {{Poisson, 2.5},
         0,
         8.20849986238988000e-02,
         9.17915001376101158e-01,
         8.20849986238988000e-02},
        {{Poisson, 800},
         700,
         1.66090785551777195e-04,
         9.99833909214448258e-01,
         2.20406317307313647e-05},
        {{Poisson, 0.01},
         3,
         9.99999999586652866e-01,
         4.13347182626334040e-10,
         1.65008305624861352e-07},
        {{Student, 1}, 1, 0.75, 0.25, 1.59154943091895346e-01},
        {{Student, 9},
         -2.5,
         1.69309138414928707e-02,
         9.83069086158507077e-01,
         2.77801205927591145e-02},
        {{Student, 9},
         0.001,
         5.00388034837013329e-01,
         4.99611965162986615e-01,
         3.88034693296791133e-01},
        {{Student, 30},
         12,
         9.99999999999721001e-01,
         2.79009270759962779e-13,
         5.80975360671610519e-13},
        {{Student, 1000},
         2,
         9.77114826753374133e-01,
         2.28851732466258187e-02,
         5.40851740097559319e-02},
        {{ChiSquared, 1},
         3.84,
         9.49956478751294853e-01,
         5.00435212487051057e-02,
         2.98468874830605593e-02},
        {{ChiSquared, 3},
         0.01,
         2.65165058655609815e-04,
         9.99734834941344408e-01,
         3.96952547477011780e-02},
        {{ChiSquared, 10},
         60,
         9.99999996375699030e-01,
         3.62430095206148823e-09,
         1.57909887599177953e-09},
        {{ChiSquared, 500},
         450,
         5.30596872280580528e-02,
         9.46940312771941906e-01,
         3.66869999431642660e-03},
        {{Fisher, 3, 12},
         3.49,
         9.49989033528223059e-01,
         5.00109664717768992e-02,
         3.72019457103187901e-02},
        {{Fisher, 1, 1},
         100,
         9.36548965138892853e-01,
         6.34510348611071334e-02,
         3.15158303152267998e-04},
        {{Fisher, 200, 150},
         0.5,
         2.45671056441073931e-06,
         9.99997543289435575e-01,
         1.53716573621885617e-04},
        {{Fisher, 7, 4},
         0.01,
         2.96228235103838164e-06,
         9.99997037717648918e-01,
         1.01501960361856792e-03},
        {{Uniform, 2, 6}, 3, 0.25, 0.75, 0.25},
        {{Exponential, 0.5},
         3,
         7.76869839851570210e-01,
         2.23130160148429818e-01,
         1.11565080074214909e-01},
        {{Exponential, 2}, 100, 1, 1.38389652673673756e-87, 2.76779305347347512e-87},
        {{Exponential, 0.001},
         0.001,
         9.99999500000166701e-07,
         9.99999000000500016e-01,
         9.99999000000499931e-04},
    };
    for (const Case& c : cases) {
        check(c.distribution, c.x, c.below, c.above);
        CHECK_THAT(density(c.distribution, c.x), WithinRel(c.height, 2e-13));
    }
}

TEST_CASE("Distribution: very large numbers") {
    // Many degrees of freedom are almost the normal distribution, and F is almost χ²/d1.
    check({Student, 1e8}, 2, 1 - 2.27501332979533760e-02, 2.27501332979533760e-02);
    check({Student, 1e8}, -36, 4.20025105164695429e-284, 1);
    check({Student, 1e99}, 1.96, 9.75002104851779516e-01, 2.49978951482204351e-02);
    const Parts parts = up_to({ChiSquared, 4}, 6);
    check({Fisher, 4, 1e99}, 1.5, parts.inside, parts.outside);
    check({Fisher, 4, 1e300}, 1.5, parts.inside, parts.outside);
    // The middle of a symmetric distribution, less half of the bar that is there
    const Distribution many{Binomial, 1e9, 0.5};
    CHECK_THAT(up_to(many, 5e8).inside, WithinRel(0.5 + density(many, 5e8) / 2, 1e-11));
}

TEST_CASE("Distribution: X between two numbers") {
    const Distribution d{Normal, 100, 15};
    CHECK_THAT(probability(d, {85, 115}).inside, WithinRel(0.68268949213708589717, 1e-15));
    CHECK_THAT(probability(d, {85, 115}).outside, WithinRel(0.31731050786291410283, 1e-15));
    CHECK_THAT(probability(d, {130, kInfinity}).inside, WithinRel(0.02275013194817920720, 1e-15));
    CHECK_THAT(probability(d, {-kInfinity, 120}).inside, WithinRel(0.90878878027413212, 1e-15));
    CHECK(probability(d, {}).inside == 1);
    CHECK(probability(d, {115, 85}).inside == 0);
    CHECK(probability(d, {100, 100}).inside == 0);
    CHECK(probability(d, {115, 85}).outside == 1);

    SECTION("a short piece keeps its digits") {
        for (const Distribution& each : kMany) {
            if (is_discrete(each.kind)) continue;
            for (const double p : {1e-9, 0.02, 0.3, 0.5, 0.9, 0.9999}) {
                const double from = quantile(each, p, 1 - p);
                for (const double part : {1e-10, 1e-6}) {
                    const double to = from + part * (each.kind == Normal ? each.second : from);
                    const double height = density(each, from + (to - from) / 2);
                    const Parts parts = probability(each, {std::min(from, to), std::max(from, to)});
                    INFO(static_cast<int>(each.kind) << " " << each.first << " from " << from);
                    CHECK_THAT(parts.inside, WithinRel(std::fabs(to - from) * height, 1e-9));
                }
            }
        }
    }
    SECTION("whole numbers: the ends can count or not") {
        const Distribution tries{Binomial, 10, 0.25};
        const auto inside = [&](double from, double to, bool with_from, bool with_to) {
            return probability(tries, {from, to, with_from, with_to}).inside;
        };
        const auto sum = [&](int from, int to) {
            double all = 0;
            for (int k = from; k <= to; ++k) all += density(tries, k);
            return all;
        };
        CHECK_THAT(inside(2, 5, true, true), WithinRel(sum(2, 5), 1e-14));
        CHECK_THAT(inside(2, 5, false, true), WithinRel(sum(3, 5), 1e-14));
        CHECK_THAT(inside(2, 5, true, false), WithinRel(sum(2, 4), 1e-14));
        CHECK_THAT(inside(2, 5, false, false), WithinRel(sum(3, 4), 1e-14));
        CHECK_THAT(inside(1.5, 5.5, false, false), WithinRel(sum(2, 5), 1e-14));
        CHECK_THAT(inside(3, 3, true, true), WithinRel(0.2502822875976562, 1e-14));
        CHECK(inside(3, 3, false, true) == 0);
        CHECK(inside(3, 4, false, false) == 0);
        CHECK(inside(3.2, 3.8, true, true) == 0);
        CHECK(inside(-kInfinity, kInfinity, true, true) == 1);
        CHECK(inside(-5, 10, true, true) == 1);
        // 0.1 · 3 · 10 is a little more than 3
        CHECK_THAT(inside(0.1 * 3 * 10, 10, true, true), WithinRel(sum(3, 10), 1e-14));
        CHECK(density(tries, 2.5) == 0);
        CHECK(density(tries, 11) == 0);
        CHECK(density(tries, -1) == 0);
        CHECK(density({Geometric, 0.5}, 0) == 0);
    }
    SECTION("a few of very many whole numbers") {
        const Distribution many{Poisson, 1e8};
        CHECK_THAT(probability(many, {1e8, 1e8 + 2}).inside,
                   WithinRel(density(many, 1e8) * (3 - 4e-8), 1e-11));
    }
}

TEST_CASE("Distribution: back from a probability") {
    const auto lower = [](const Distribution& d, double p) { return quantile(d, p, 1 - p); };
    CHECK_THAT(lower({Normal, 100, 15}, 0.95), WithinRel(124.67280440427209, 1e-14));
    CHECK_THAT(lower({Normal, 0, 1}, 0.975), WithinRel(1.9599639845400542, 1e-14));
    CHECK_THAT(lower({Student, 9}, 0.975), WithinRel(2.2621571627982055, 1e-14));
    CHECK_THAT(lower({ChiSquared, 3}, 0.95), WithinRel(7.8147279032511774, 1e-14));
    CHECK_THAT(lower({Uniform, 2, 6}, 0.25), WithinRel(3.0, 1e-15));
    CHECK_THAT(lower({Exponential, 0.5}, 0.5), WithinRel(2 * std::log(2.0), 1e-15));
    CHECK(lower({Normal, 100, 15}, 0.5) == 100);
    CHECK(lower({Student, 4}, 0.5) == 0);
    CHECK(lower({Binomial, 10, 0.25}, 0.9) == 4);
    CHECK(lower({Geometric, 1.0 / 6}, 0.5) == 4);
    CHECK(lower({Poisson, 1e8}, 0.5) == 1e8);
    // A probability with many nines: 1 - p has lost its digits, so it comes with it.
    CHECK_THAT(quantile({Normal, 0, 1}, 1, 1e-40), WithinRel(13.31092137142517, 1e-14));

    CHECK(lower({Normal, 100, 15}, 0) == -kInfinity);
    CHECK(lower({Normal, 100, 15}, 1) == kInfinity);
    CHECK(lower({ChiSquared, 3}, 0) == 0);
    CHECK(lower({Uniform, 2, 6}, 1) == 6);
    CHECK(lower({Binomial, 10, 0.25}, 1) == 10);
    CHECK(lower({Geometric, 0.5}, 0) == 1);

    for (const Distribution& d : kMany) {
        for (const double p : {1e-12, 0.001, 0.25, 0.5, 0.7, 0.99, 0.999999}) {
            INFO(static_cast<int>(d.kind) << " " << d.first << ", " << d.second << " p " << p);
            const double x = lower(d, p);
            const Parts parts = up_to(d, x);
            if (is_discrete(d.kind)) {
                CHECK(x == std::floor(x));
                CHECK(parts.inside >= p * (1 - 1e-14));
                CHECK(up_to(d, x - 1).inside < p);
            } else {
                CHECK_THAT(parts.inside, WithinRel(p, 1e-12));
                CHECK_THAT(parts.outside, WithinRel(1 - p, 1e-9));
            }
        }
    }
}

TEST_CASE("Distribution: mean and variance") {
    for (const Distribution& d : kMany) {
        INFO(static_cast<int>(d.kind) << " " << d.first << ", " << d.second);
        const auto m = mean(d);
        const auto v = variance(d);
        if (!m || !v) continue;
        double sum = 0;
        double squares = 0;
        const double left_out = 1e-13;
        if (is_discrete(d.kind)) {
            for (double k = 0; k <= quantile(d, 1, left_out); ++k) {
                sum += k * density(d, k);
                squares += (k - *m) * (k - *m) * density(d, k);
            }
        } else {
            // The mean of x over pieces that all have the same probability, in their middles
            constexpr int kPieces = 2000;
            for (int i = 0; i < kPieces; ++i) {
                const double p = (i + 0.5) / kPieces;
                const double x = quantile(d, p, 1 - p);
                sum += x / kPieces;
                squares += (x - *m) * (x - *m) / kPieces;
            }
        }
        // Those with a long tail need more pieces.
        const double tolerance = is_discrete(d.kind) ? 1e-9 : d.kind == Fisher ? 0.05 : 0.01;
        CHECK_THAT(sum, WithinAbs(*m, tolerance * (std::fabs(*m) + std::sqrt(*v))));
        if (d.kind == Fisher || d.kind == Student) continue;
        CHECK_THAT(squares, WithinRel(*v, tolerance));
    }
    CHECK_FALSE(mean({Student, 1}).has_value());
    CHECK(mean({Student, 1.5}) == 0);
    CHECK_FALSE(variance({Student, 2}).has_value());
    CHECK_THAT(variance({Student, 3}).value(), WithinRel(3.0, 1e-15));
    CHECK_FALSE(mean({Fisher, 5, 2}).has_value());
    CHECK_FALSE(variance({Fisher, 5, 4}).has_value());
    CHECK_THAT(mean({Fisher, 5, 10}).value(), WithinRel(1.25, 1e-15));
    CHECK_THAT(variance({Fisher, 5, 10}).value(), WithinRel(1.3541666666666667, 1e-15));
}

TEST_CASE("Distribution: numbers that cannot be") {
    const auto wrong = [](auto kind, double first, double second = 1) {
        const auto made = make_distribution(kind, first, second);
        return made ? -1 : static_cast<int>(made.error());
    };
    CHECK(wrong(Normal, -5, 2) == -1);
    CHECK(wrong(Normal, 0, 0) == 1);
    CHECK(wrong(Normal, 0, -2) == 1);
    CHECK(wrong(Normal, kInfinity, 1) == 0);
    CHECK(wrong(Binomial, 10, 0) == -1);
    CHECK(wrong(Binomial, 10, 1) == -1);
    CHECK(wrong(Binomial, 10, 1.01) == 1);
    CHECK(wrong(Binomial, 2.5, 0.5) == 0);
    CHECK(wrong(Binomial, 0, 0.5) == 0);
    CHECK(wrong(Binomial, 1e10, 0.5) == 0);
    CHECK(wrong(Geometric, 0) == 0);
    CHECK(wrong(Geometric, 1) == -1);
    CHECK(wrong(Poisson, 0) == 0);
    CHECK(wrong(Student, -1) == 0);
    CHECK(wrong(Student, 1e99) == -1);
    CHECK(wrong(ChiSquared, 2.5) == -1);
    CHECK(wrong(Fisher, 3, 0) == 1);
    CHECK(wrong(Uniform, 3, 3) == 1);
    CHECK(wrong(Exponential, 0) == 0);
    // Rounding does not make 3 tries impossible.
    CHECK(make_distribution(Binomial, 0.1 * 3 * 10, 0.5).value().first == 3);
}

TEST_CASE("Distribution: what a graph shows") {
    const View normal = good_view({Normal, 100, 15});
    CHECK(normal.from == 40);
    CHECK(normal.to == 160);
    const View tries = good_view({Binomial, 10, 0.25});
    CHECK(tries.from == 0);
    CHECK(tries.to == 10);
    for (const Distribution& d : kMany) {
        INFO(static_cast<int>(d.kind) << " " << d.first << ", " << d.second);
        const View view = good_view(d);
        REQUIRE(view.from < view.to);
        CHECK(probability(d, {view.from, view.to}).inside > 0.85);
        CHECK(std::isfinite(view.top));
        CHECK(view.top > 0);
        // Only a curve that comes from infinity is higher.
        double highest = 0;
        for (int i = 1; i <= 1000; ++i) {
            const double x = view.from + (view.to - view.from) * i / 1000;
            highest = std::max(highest, density(d, is_discrete(d.kind) ? std::round(x) : x));
        }
        if (std::isfinite(density(d, 0))) CHECK(highest <= view.top * (1 + 1e-12));
        CHECK(highest > 0.9 * view.top);
    }
}

TEST_CASE("Distribution: closing in on the place where a function is 0") {
    CHECK_THAT(crossing([](double x) { return x * x * x - 2; }, 0, 2),
               WithinRel(std::cbrt(2.0), 1e-15));
    CHECK_THAT(crossing([](double x) { return 1 - x * 1e-200; }, 0, 1e300),
               WithinRel(1e200, 1e-15));
    CHECK(crossing([](double x) { return x; }, 0, 5) == 0);
    CHECK(crossing([](double x) { return x - 5; }, 0, 5) == 5);
    // Infinite values say on which side it is.
    CHECK_THAT(crossing([](double x) { return std::log(x); }, 0, 1000), WithinAbs(1, 1e-15));
}
