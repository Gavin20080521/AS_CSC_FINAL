// Tests for the numbers with which a formula fits points best (libs/stats).

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <cmath>
#include <cstddef>
#include <functional>
#include <limits>
#include <numbers>
#include <random>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "calc/stats/fit.hpp"
#include "calc/stats/model.hpp"
#include "evaluation.hpp"
#include "seed.hpp"
#include "wide_functions.hpp"

using calc::stats::Evaluation;
using calc::stats::Fit;
using calc::stats::fit;
using calc::stats::Model;
using calc::stats::NoFit;
using calc::stats::Operation;
using calc::stats::Samples;
using calc::stats::Wide;
using Catch::Matchers::WithinAbs;
using Catch::Matchers::WithinRel;

namespace {

using Column = std::vector<double>;
using Reason = NoFit::Reason;

// A part of a formula, so that a model can be written like a * exp(b * x) + c
struct Term {
    Model* model = nullptr;
    std::size_t step = 0;
};
Term number(Term like, double value) { return {like.model, like.model->number(value)}; }
Term join(Operation operation, Term a, Term b) {
    return {a.model, a.model->add(operation, a.step, b.step)};
}
Term apply(Operation operation, Term a) { return {a.model, a.model->add(operation, a.step)}; }
Term operator+(Term a, Term b) { return join(Operation::Add, a, b); }
Term operator-(Term a, Term b) { return join(Operation::Subtract, a, b); }
Term operator*(Term a, Term b) { return join(Operation::Multiply, a, b); }
Term operator/(Term a, Term b) { return join(Operation::Divide, a, b); }
Term operator-(Term a) { return apply(Operation::Negate, a); }
Term operator+(double a, Term b) { return number(b, a) + b; }
Term operator-(double a, Term b) { return number(b, a) - b; }
Term operator*(double a, Term b) { return number(b, a) * b; }
Term operator/(double a, Term b) { return number(b, a) / b; }
Term operator/(Term a, double b) { return a / number(a, b); }
Term power(Term a, Term b) { return join(Operation::Power, a, b); }
Term power(Term a, double b) { return power(a, number(a, b)); }
Term power(double a, Term b) { return power(number(b, a), b); }
Term cube_root(Term a) { return join(Operation::OddPower, a, number(a, 1.0 / 3)); }
Term exp(Term a) { return apply(Operation::Exp, a); }
Term ln(Term a) { return apply(Operation::Ln, a); }
Term sqrt(Term a) { return apply(Operation::Sqrt, a); }
Term sin(Term a) { return apply(Operation::Sin, a); }
Term cos(Term a) { return apply(Operation::Cos, a); }
Term tan(Term a) { return apply(Operation::Tan, a); }
Term asin(Term a) { return apply(Operation::Asin, a); }
Term acos(Term a) { return apply(Operation::Acos, a); }
Term atan(Term a) { return apply(Operation::Atan, a); }
Term abs(Term a) { return apply(Operation::Abs, a); }

// The model for a formula of x and of N unknown numbers
template <std::size_t N, class Formula>
Model model(Formula formula) {
    Model result;
    const std::array x{Term{&result, result.input(0)}};
    std::array<Term, N> unknowns;
    for (std::size_t k = 0; k < N; ++k) unknowns[k] = {&result, result.unknown(k)};
    std::apply(formula, std::tuple_cat(x, unknowns));
    return result;
}

Samples points(const std::vector<std::pair<double, double>>& all) {
    Samples samples{.inputs = {{}}};
    for (const auto& [x, y] : all) {
        samples.inputs[0].push_back(x);
        samples.y.push_back(y);
    }
    return samples;
}

Column values(const Model& model, const Column& numbers, const Column& xs) {
    const std::vector<Column> inputs{xs};
    Evaluation<double> evaluation(model, inputs, xs.size());
    evaluation.calculate(numbers, 0);
    return evaluation.values();
}

// Points on a curve
Samples curve(const Column& xs, const std::function<double(double)>& f) {
    Samples samples{.inputs = {xs}};
    for (const double x : xs) samples.y.push_back(f(x));
    return samples;
}

Column from_to(double from, double to, double step = 1) {
    Column xs;
    const auto count = static_cast<int>(std::lround((to - from) / step));
    for (int i = 0; i <= count; ++i) xs.push_back(from + i * step);
    return xs;
}

Fit found(const Model& model, const Samples& samples) {
    const auto result = fit(model, samples);
    if (!result) FAIL("no fit: reason " << static_cast<int>(result.error().reason));
    return *result;
}

Reason reason(const Model& model, const Samples& samples) {
    const auto result = fit(model, samples);
    REQUIRE_FALSE(result.has_value());
    return result.error().reason;
}

void check_numbers(const Fit& fit, const Column& expected, double relative) {
    REQUIRE(fit.unknowns.size() == expected.size());
    for (std::size_t k = 0; k < expected.size(); ++k) {
        INFO("unknown number " << k);
        CHECK_THAT(fit.unknowns[k], WithinRel(expected[k], relative));
    }
}

double sum_of_squares(const Fit& fit, const Samples& samples) {
    double mean = 0;
    for (const double y : samples.y) mean += y / static_cast<double>(samples.y.size());
    double total = 0;
    for (const double y : samples.y) total += (y - mean) * (y - mean);
    return fit.unexplained * total;
}

const Model kLine = model<2>([](Term x, Term m, Term b) { return m * x + b; });
const Model kThroughZero = model<1>([](Term x, Term k) { return k * x; });
const Model kGrowth = model<2>([](Term x, Term a, Term k) { return a * exp(k * x); });
const Model kGrowthFrom =
    model<3>([](Term x, Term a, Term k, Term c) { return a * exp(k * x) + c; });
const Model kWave =
    model<4>([](Term x, Term a, Term b, Term c, Term d) { return a * sin(b * x + c) + d; });

}  // namespace

TEST_CASE("Fit: a line") {
    const Fit through_two = found(kLine, points({{3, -5}, {-1, 3}}));
    CHECK(through_two.unknowns == Column{-2, 1});
    CHECK(through_two.unexplained == 0);
    // y = x/2 + 7/6 misses these by -1/6, 1/3 and -1/6.
    const Fit near_three = found(kLine, points({{0, 1}, {1, 2}, {2, 2}}));
    CHECK(near_three.unknowns == Column{0.5, 7.0 / 6});
    CHECK_THAT(near_three.unexplained, WithinRel(0.25, 1e-15));
    // Each point counts, also at an x that is there already.
    const Fit repeated = found(kLine, points({{2, 7}, {0, 1}, {0, 3}, {2, 5}, {0, 2}}));
    CHECK(repeated.unknowns == Column{2, 2});
    // One number: the best one for y = k x is 22/14.
    const Samples three = points({{1, 1}, {2, 3}, {3, 5}});
    CHECK(found(kThroughZero, three).unknowns == Column{22.0 / 14});
    // None: how well a formula without unknown numbers fits
    const Model known = model<0>([](Term x) { return 2 * x; });
    CHECK_THAT(found(known, three).unexplained, WithinRel(3.0 / 8, 1e-15));
}

TEST_CASE("Fit: reference data of NIST for formulas like m x + b") {
    // https://www.itl.nist.gov/div898/strd/lls/lls.shtml, with the certified results
    const Samples norris = points({
        {0.2, 0.1},     {337.4, 338.8}, {118.2, 118.1}, {884.6, 888.0}, {10.1, 9.2},
        {226.5, 228.1}, {666.3, 668.5}, {996.3, 998.5}, {448.6, 449.1}, {777.0, 778.9},
        {558.2, 559.2}, {0.4, 0.3},     {0.6, 0.1},     {775.5, 778.1}, {666.9, 668.8},
        {338.0, 339.3}, {447.5, 448.9}, {11.6, 10.8},   {556.0, 557.7}, {228.1, 228.3},
        {995.8, 998.0}, {887.6, 888.8}, {120.2, 119.6}, {0.3, 0.3},     {0.3, 0.6},
        {556.8, 557.6}, {339.1, 339.3}, {887.2, 888.0}, {999.0, 998.5}, {779.0, 778.9},
        {11.1, 10.2},   {118.3, 117.6}, {229.2, 228.9}, {669.1, 668.4}, {448.9, 449.2},
        {0.5, 0.2},
    });
    const Fit line = found(kLine, norris);
    check_numbers(line, {1.00211681802045, -0.262323073774029}, 1e-14);
    CHECK_THAT(1 - line.unexplained, WithinAbs(0.999993745883712, 1e-15));

    const Samples no_intercept_1 = curve(from_to(60, 70), [](double x) { return x + 70; });
    check_numbers(found(kThroughZero, no_intercept_1), {2.07438016528926}, 1e-14);
    const Samples no_intercept_2 = points({{4, 3}, {5, 4}, {6, 4}});
    check_numbers(found(kThroughZero, no_intercept_2), {0.727272727272727}, 1e-14);

    // Wampler1 and Wampler2: powers of x up to x^5, which are almost made of each other
    const Model powers = model<6>([](Term x, Term a, Term b, Term c, Term d, Term e, Term f) {
        return a + b * x + c * power(x, 2) + d * power(x, 3) + e * power(x, 4) + f * power(x, 5);
    });
    for (const double t : {1.0, 0.1}) {
        Column expected;
        for (int i = 0; i <= 5; ++i) expected.push_back(std::pow(t, i));
        const Samples wampler = curve(from_to(0, 20), [&](double x) {
            double sum = 0;
            for (int i = 5; i >= 0; --i) sum = expected[static_cast<std::size_t>(i)] + x * sum;
            return sum;
        });
        const Fit fit = found(powers, wampler);
        check_numbers(fit, expected, 1e-9);
        CHECK(fit.unexplained == 0);
    }
}

TEST_CASE("Fit: reference data of NIST for other formulas, without starting values") {
    // https://www.itl.nist.gov/div898/strd/nls/nls_main.shtml, with the certified numbers and sums
    // of squares. NIST gives two sets of starting values for each; none are used here.
    struct Example {
        std::string name;
        Model model;
        Samples samples;
        Column expected;
        double sum;
    };
    const Column misra_x{77.6,  114.9, 141.1, 190.8, 239.9, 289.0, 332.8,
                         378.4, 434.8, 477.3, 536.8, 593.1, 689.1, 760.0};
    const Column misra_y{10.07, 14.73, 17.94, 23.93, 29.61, 35.18, 40.02,
                         44.82, 50.76, 55.05, 61.01, 66.40, 75.47, 81.78};
    const Samples misra{{misra_x}, misra_y};
    const Samples dan_wood = points({{1.309, 2.138},
                                     {1.471, 3.421},
                                     {1.490, 3.597},
                                     {1.565, 4.340},
                                     {1.611, 4.882},
                                     {1.680, 5.660}});
    const Samples rat42{{{9, 14, 21, 28, 42, 57, 63, 70, 79}},
                        {8.930, 10.800, 18.590, 22.330, 39.350, 56.110, 61.730, 64.620, 67.080}};
    const Samples rat43{{from_to(1, 15)},
                        {16.08, 33.83, 65.80, 97.20, 191.55, 326.20, 386.87, 520.53, 590.03, 651.92,
                         724.93, 699.56, 689.96, 637.56, 717.41}};
    const Samples box_bod{{{1, 2, 3, 5, 7, 10}}, {109, 149, 149, 191, 213, 224}};
    const Samples mgh09{
        {{4, 2, 1, 0.5, 0.25, 0.167, 0.125, 0.1, 0.0833, 0.0714, 0.0625}},
        {0.1957, 0.1947, 0.1735, 0.1600, 0.0844, 0.0627, 0.0456, 0.0342, 0.0323, 0.0235, 0.0246}};
    const Samples mgh10{{from_to(50, 125, 5)},
                        {34780, 28610, 23650, 19630, 16370, 13720, 11540, 9744, 8261, 7030, 6005,
                         5147, 4427, 3820, 3307, 2872}};
    const Model rising = model<2>([](Term x, Term a, Term b) { return a * (1 - exp(-(b * x))); });
    const std::vector<Example> examples{
        {"Misra1a", rising, misra, {2.3894212918e2, 5.5015643181e-4}, 1.2455138894e-1},
        {"Misra1b",
         model<2>([](Term x, Term a, Term b) { return a * (1 - power(1 + b * x / 2, -2)); }),
         misra,
         {3.3799746163e2, 3.9039091287e-4},
         7.5464681533e-2},
        {"Misra1c",
         model<2>([](Term x, Term a, Term b) { return a * (1 - power(1 + 2 * b * x, -0.5)); }),
         misra,
         {6.3642725809e2, 2.0813627256e-4},
         4.0966836971e-2},
        {"Misra1d",
         model<2>([](Term x, Term a, Term b) { return a * b * x / (1 + b * x); }),
         misra,
         {4.3736970754e2, 3.0227324449e-4},
         5.6419295283e-2},
        {"DanWood",
         model<2>([](Term x, Term a, Term b) { return a * power(x, b); }),
         dan_wood,
         {7.6886226176e-1, 3.8604055871},
         4.3173084083e-3},
        {"Rat42",
         model<3>([](Term x, Term a, Term b, Term c) { return a / (1 + exp(b - c * x)); }),
         rat42,
         {7.2462237576e1, 2.6180768402, 6.7359200066e-2},
         8.0565229338},
        {"Rat43",
         model<4>([](Term x, Term a, Term b, Term c, Term d) {
             return a / power(1 + exp(b - c * x), 1 / d);
         }),
         rat43,
         {6.9964151270e2, 5.2771253025, 7.5962938329e-1, 1.2792483859},
         8.7864049080e3},
        {"BoxBOD", rising, box_bod, {2.1380940889e2, 5.4723748542e-1}, 1.1680088766e3},
        {"MGH09",
         model<4>([](Term x, Term a, Term b, Term c, Term d) {
             return a * (power(x, 2) + x * b) / (power(x, 2) + x * c + d);
         }),
         mgh09,
         {1.9280693458e-1, 1.9128232873e-1, 1.2305650693e-1, 1.3606233068e-1},
         3.0750560385e-4},
        {"MGH10",
         model<3>([](Term x, Term a, Term b, Term c) { return a * exp(b / (x + c)); }),
         mgh10,
         {5.6096364710e-3, 6.1813463463e3, 3.4522363462e2},
         8.7945855171e1},
    };
    for (const Example& example : examples) {
        INFO(example.name);
        const Fit fit = found(example.model, example.samples);
        check_numbers(fit, example.expected, 1e-10);
        CHECK_THAT(sum_of_squares(fit, example.samples), WithinRel(example.sum, 1e-10));
    }
}

TEST_CASE("Fit: points that are exactly on a curve give its numbers, and 0 where they should") {
    const Column xs = from_to(1, 10);
    const Fit line = found(kLine, curve(xs, [](double x) { return 0.3 * x; }));
    CHECK_THAT(line.unknowns[0], WithinRel(0.3, 1e-15));
    CHECK(line.unknowns[1] == 0);  // not 1e-16
    CHECK(line.unexplained == 0);
    const Model cubic = model<4>([](Term x, Term a, Term b, Term c, Term d) {
        return a * power(x, 3) + b * power(x, 2) + c * x + d;
    });
    const Fit flat_cubic = found(cubic, curve(xs, [](double x) { return 0.3 * x + 1.2; }));
    CHECK(flat_cubic.unknowns[0] == 0);
    CHECK(flat_cubic.unknowns[1] == 0);
    CHECK_THAT(flat_cubic.unknowns[2], WithinRel(0.3, 1e-14));
    CHECK_THAT(flat_cubic.unknowns[3], WithinRel(1.2, 1e-14));
    // a e^(k x) + c, where c is not needed
    const Fit growth = found(kGrowthFrom, curve(xs, [](double x) { return 3 * std::exp(x / 2); }));
    CHECK_THAT(growth.unknowns[0], WithinRel(3, 1e-13));
    CHECK_THAT(growth.unknowns[1], WithinRel(0.5, 1e-13));
    CHECK(growth.unknowns[2] == 0);
    CHECK(growth.unexplained == 0);
    // For years, d would hardly be missed, and not c either. d is the one that is 0.
    const Fit years = found(cubic, curve(from_to(2000, 2012, 2), [](double x) {
                                return ((-1.5 * x - 0.5) * x - 1.5) * x;
                            }));
    check_numbers(years, {-1.5, -0.5, -1.5, 0}, 1e-12);
    // At these places the slopes by p and q are the same, and that by h is infinite.
    const Model product =
        model<3>([](Term x, Term a, Term p, Term q) { return a * (x - p) * (x - q); });
    const Fit touching =
        found(product, curve(from_to(0.5, 3, 0.25), [](double x) { return -7 * x * x; }));
    CHECK_THAT(touching.unknowns[0], WithinRel(-7, 1e-6));
    CHECK(std::fabs(touching.unknowns[1]) < 1e-6);
    CHECK(std::fabs(touching.unknowns[2]) < 1e-6);
    const Model steep =
        model<3>([](Term x, Term a, Term h, Term k) { return a * cube_root(x - h) + k; });
    check_numbers(
        found(steep, curve(from_to(1, 9), [](double x) { return 4 * std::cbrt(x - 5) + 1.5; })),
        {4, 5, 1.5}, 1e-12);
}

TEST_CASE("Fit: every function that a formula can have") {
    struct Example {
        std::string name;
        Model model;
        Column xs;
        std::function<double(double)> f;
        Column expected;
    };
    const Column few = from_to(0.5, 5, 0.5);
    const std::vector<Example> examples{
        {"a ln(x + b)",
         model<2>([](Term x, Term a, Term b) { return a * ln(x + b); }),
         few,
         [](double x) { return 2.5 * std::log(x + 3); },
         {2.5, 3}},
        {"a √(x + b)",
         model<2>([](Term x, Term a, Term b) { return a * sqrt(x + b); }),
         few,
         [](double x) { return 2.5 * std::sqrt(x + 3); },
         {2.5, 3}},
        {"a ∛(x - b)",
         model<2>([](Term x, Term a, Term b) { return a * cube_root(x - b); }),
         few,
         [](double x) { return 2.5 * std::cbrt(x - 2.2); },
         {2.5, 2.2}},
        {"a cos(b x)",
         model<2>([](Term x, Term a, Term b) { return a * cos(b * x); }),
         few,
         [](double x) { return 2.5 * std::cos(1.5 * x); },
         {2.5, 1.5}},
        {"a tan(b x)",
         model<2>([](Term x, Term a, Term b) { return a * tan(b * x); }),
         few,
         [](double x) { return 2.5 * std::tan(0.3 * x); },
         {2.5, 0.3}},
        {"a asin(x/b)",
         model<2>([](Term x, Term a, Term b) { return a * asin(x / b); }),
         few,
         [](double x) { return 2.5 * std::asin(x / 6); },
         {2.5, 6}},
        {"a acos(x/b)",
         model<2>([](Term x, Term a, Term b) { return a * acos(x / b); }),
         few,
         [](double x) { return 2.5 * std::acos(x / 6); },
         {2.5, 6}},
        {"a atan(x/b)",
         model<2>([](Term x, Term a, Term b) { return a * atan(x / b); }),
         few,
         [](double x) { return 2.5 * std::atan(x / 0.7); },
         {2.5, 0.7}},
        {"a 2^(-x/b)",
         model<2>([](Term x, Term a, Term b) { return a * power(2, -x / b); }),
         few,
         [](double x) { return 2.5 * std::pow(2, -x / 0.7); },
         {2.5, 0.7}},
        {"a b^x",
         model<2>([](Term x, Term a, Term b) { return a * power(b, x); }),
         few,
         [](double x) { return 2.5 * std::pow(0.7, x); },
         {2.5, 0.7}},
        {"a (x - b)^2 + c",
         model<3>([](Term x, Term a, Term b, Term c) { return a * power(x - b, 2) + c; }),
         few,
         [](double x) { return -1.5 * (x - 7) * (x - 7) + 4; },
         {-1.5, 7, 4}},
        {"a/(x + b) + c",
         model<3>([](Term x, Term a, Term b, Term c) { return a / (x + b) + c; }),
         few,
         [](double x) { return 3 / (x - 5.2) + 4; },
         {3, -5.2, 4}},
        // The corner is at one of the points, or between two.
        {"a |x - b| + c",
         model<3>([](Term x, Term a, Term b, Term c) { return a * abs(x - b) + c; }),
         few,
         [](double x) { return 3 * std::fabs(x - 2) + 4; },
         {3, 2, 4}},
        {"a |x - b| + c",
         model<3>([](Term x, Term a, Term b, Term c) { return a * abs(x - b) + c; }),
         few,
         [](double x) { return 3 * std::fabs(x - 2.3) + 4; },
         {3, 2.3, 4}},
        {"c/(1 + a e^(-k x))",
         model<3>([](Term x, Term c, Term a, Term k) { return c / (1 + a * exp(-(k * x))); }),
         few,
         [](double x) { return 40 / (1 + 25 * std::exp(-1.4 * x)); },
         {40, 25, 1.4}},
        {"a e^(-((x - b)/c)²)",
         model<3>([](Term x, Term a, Term b, Term c) { return a * exp(-power((x - b) / c, 2)); }),
         few,
         [](double x) { return 40 * std::exp(-std::pow((x - 1.8) / 0.9, 2)); },
         {40, 1.8, 0.9}},
        // u² can only be positive, and u is.
        {"√(u² + 2 a x)",
         model<2>([](Term x, Term u, Term a) { return sqrt(power(u, 2) + 2 * a * x); }),
         few,
         [](double x) { return std::sqrt(9 + 4 * x); },
         {3, 2}},
    };
    for (const Example& example : examples) {
        INFO(example.name);
        const Fit fit = found(example.model, curve(example.xs, example.f));
        check_numbers(fit, example.expected, 1e-11);
        CHECK(fit.unexplained == 0);
    }
}

TEST_CASE("Fit: any units, and years for x") {
    // The R of a circuit is 10^6 if C is 10^-6.
    const Model discharge =
        model<2>([](Term x, Term v, Term r) { return v * exp(-x / (r * number(r, 2.2e-6))); });
    const Samples voltage =
        curve(from_to(0, 5, 0.5), [](double t) { return 9 * std::exp(-t / (4.7e5 * 2.2e-6)); });
    check_numbers(found(discharge, voltage), {9, 4.7e5}, 1e-12);

    const Column years = from_to(1990, 2020, 2);
    const Samples straight = curve(years, [](double x) { return 2 * x - 3900; });
    CHECK(found(kLine, straight).unknowns == Column{2, -3900});
    // 3 e^(0.05 (x - 2000)): a is 3 e^-100.
    const Samples growing = curve(years, [](double x) { return 3 * std::exp(0.05 * (x - 2000)); });
    check_numbers(found(kGrowth, growing), {3 * std::exp(-100), 0.05}, 1e-11);
    const Model parabola =
        model<3>([](Term x, Term a, Term b, Term c) { return a * power(x, 2) + b * x + c; });
    const Samples bent = curve(years, [](double x) { return 0.25 * (x - 2004) * (x - 2004) + 7; });
    check_numbers(found(parabola, bent), {0.25, -1002, 1004011}, 1e-12);

    // Very small and very large numbers
    for (const double size : {1e-200, 1e-19, 1e12, 1e200}) {
        INFO(size);
        const Samples scaled = curve(from_to(1, 8), [&](double x) { return size * (2 * x + 1); });
        check_numbers(found(kLine, scaled), {2 * size, size}, 1e-14);
        Samples wide = points({{1, 3}, {2, 5}, {3, 7.5}, {4, 9}});
        for (double& x : wide.inputs[0]) x *= size;
        check_numbers(found(kLine, wide), {2.05 / size, 1}, 1e-13);
    }
}

TEST_CASE("Fit: of numbers that fit equally well, those that a person would write") {
    const auto wave = [](double a, double b, double c, double d) {
        return curve(from_to(0, 12, 0.5), [=](double x) { return a * std::sin(b * x + c) + d; });
    };
    // -3 sin(-2x - 1) + 4 is 3 sin(2x + 1) + 4, and 7 is 7 - 2π.
    check_numbers(found(kWave, wave(-3, -2, -1, 4)), {3, 2, 1, 4}, 1e-11);
    check_numbers(found(kWave, wave(3, 2, 7, 4)), {3, 2, 7 - 2 * std::numbers::pi, 4}, 1e-11);
    check_numbers(found(kWave, wave(-3, 2, 1, 4)), {3, 2, 1 - std::numbers::pi, 4}, 1e-11);
    // The width of a bell is squared.
    const Model bell = model<3>([](Term x, Term a, Term b, Term c) {
        return a * exp(-power(x - b, 2) / (2 * power(c, 2)));
    });
    const Samples hill =
        curve(from_to(0, 9), [](double x) { return 5 * std::exp(-(x - 4) * (x - 4) / 4.5); });
    check_numbers(found(bell, hill), {5, 4, 1.5}, 1e-11);

    // With the other sign of k, d changes too: -3/(1 + e^(1.5 (x - 10))) - 5 goes from -8 to -5.
    const Model step_up = model<4>(
        [](Term x, Term c, Term k, Term h, Term d) { return c / (1 + exp(-k * (x - h))) + d; });
    const Samples rising =
        curve(from_to(1, 16), [](double x) { return -3 / (1 + std::exp(1.5 * (x - 10))) - 5; });
    const Fit positive = found(step_up, rising);
    check_numbers(positive, {3, 1.5, 10, -8}, 1e-12);
    CHECK(positive.unexplained == 0);
    // A cosine that is written as a sine, with a π of 16 digits
    const Model cosine = model<3>(
        [](Term x, Term a, Term b, Term c) { return a * sin(std::numbers::pi / 2 + b * x) + c; });
    for (const double b : {0.3, 0.458, 0.7, 1.1}) {
        const Samples swing =
            curve(from_to(0, 8), [&](double x) { return 1.35 * std::cos(b * x) + 6.7; });
        check_numbers(found(cosine, swing), {1.35, b, 6.7}, 1e-12);
    }
    // For years, 2/(x - 7) and 2/(x + 7) are almost the same, but not quite.
    const Model hyperbola =
        model<3>([](Term x, Term a, Term b, Term c) { return a / (x - b) + c; });
    const Fit left =
        found(hyperbola, curve(from_to(2000, 2010, 2), [](double x) { return 2 / (x + 7) + 5; }));
    check_numbers(left, {2, -7, 5}, 1e-4);
    CHECK(left.unexplained == 0);
}

TEST_CASE("Fit: when there are no best numbers") {
    const Samples on_a_line = curve(from_to(1, 10), [](double x) { return 0.3 * x + 1.2; });
    CHECK(reason(kLine, points({{1, 2}})) == Reason::TooFewSamples);
    CHECK(reason(kLine, points({})) == Reason::TooFewSamples);
    // Two points above each other are one x.
    CHECK(reason(kLine, points({{1, 2}, {1, 3}})) == Reason::TooFewSamples);
    CHECK(reason(kGrowthFrom, points({{1, 2}, {2, 3}, {2, 4}})) == Reason::TooFewSamples);

    const Model logarithm = model<2>([](Term x, Term a, Term b) { return a + b * ln(x); });
    CHECK(reason(logarithm, points({{0, 1}, {1, 2}, {2, 3}})) == Reason::NoValue);
    // x^n has no value for x < 0, but for whole n. Those do not make a curve that can be looked
    // for.
    const Model power_of_x = model<2>([](Term x, Term a, Term n) { return a * power(x, n); });
    CHECK(reason(power_of_x, points({{-2, 4}, {-1, 1}, {1, 1}, {2, 4}})) == Reason::NoValue);

    // On a line, the corner of |x - h| can be anywhere beside the points. These are rounded, so
    // that they are not exactly on one.
    const Model corner = model<3>(
        [](Term x, Term a, Term h, Term c) { return a * apply(Operation::Abs, x - h) + c; });
    CHECK(reason(corner, points({{0.28759, 2.015},
                                 {1.8493, 6.835},
                                 {3.411, 11.66},
                                 {4.9726, 16.48},
                                 {6.5343, 21.3},
                                 {8.096, 26.12},
                                 {9.6577, 30.94},
                                 {11.219, 35.76},
                                 {12.781, 40.58}})) == Reason::Undetermined);

    // x^n with n = -644 is best, because the first y is so large. The a of a x^n would be 10^-3000.
    CHECK(reason(power_of_x, points({{0.0002, 58}, {0.0004, -1}, {0.0006, 5}})) ==
          Reason::OutOfRange);

    // A line is a e^(k x) + c with an endless a and c.
    CHECK(reason(kGrowthFrom, on_a_line) == Reason::NoEnd);
    const Model vertex =
        model<3>([](Term x, Term a, Term b, Term c) { return a * power(x - b, 2) + c; });
    CHECK(reason(vertex, on_a_line) == Reason::NoEnd);
}

TEST_CASE("Fit: a formula with more unknown numbers than it needs") {
    struct Case {
        std::string formula;
        Model model;
        Column numbers;  // for the points
        std::vector<std::size_t> needless;
    };
    const std::vector<Case> cases = {
        // Only R C matters.
        {"v e^(-x/(r c))",
         model<3>([](Term x, Term v, Term r, Term c) { return v * exp(-x / (r * c)); }),
         {9, 2000, 0.001},
         {1, 2}},
        {"a x + b x",
         model<2>([](Term x, Term a, Term b) { return a * x + b * x; }),
         {1, 2},
         {0, 1}},
        {"a + b + c x",
         model<3>([](Term x, Term a, Term b, Term c) { return a + b + c * x; }),
         {1, 2, 3},
         {0, 1}},
        {"a e^(k x + c)",
         model<3>([](Term x, Term a, Term k, Term c) { return a * exp(k * x + c); }),
         {3, 0.5, 0.1},
         {0, 2}},
        {"a b^(x - c)",
         model<3>([](Term x, Term a, Term b, Term c) { return a * power(b, x - c); }),
         {3, 1.2, 4},
         {0, 2}},
        {"a (b x)^n",
         model<3>([](Term x, Term a, Term b, Term n) { return a * power(b * x, n); }),
         {3, 2, 1.5},
         {0, 1}},
        {"a ln(b x) + c",
         model<3>([](Term x, Term a, Term b, Term c) { return a * ln(b * x) + c; }),
         {3, 2, 1},
         {1, 2}},
        {"a sqrt(b x + c)",
         model<3>([](Term x, Term a, Term b, Term c) { return a * sqrt(b * x + c); }),
         {2, 3, 1},
         {0, 1, 2}},
        {"a (b (x - c))^2 + d",
         model<4>(
             [](Term x, Term a, Term b, Term c, Term d) { return a * power(b * (x - c), 2) + d; }),
         {2, 3, 4, 5},
         {0, 1}},
        {"(a x + b)/(c x + d)",
         model<4>([](Term x, Term a, Term b, Term c, Term d) { return (a * x + b) / (c * x + d); }),
         {2, 3, 1, 5},
         {0, 1, 2, 3}},
        {"a sin(b (x - c) + d)",
         model<4>([](Term x, Term a, Term b, Term c, Term d) { return a * sin(b * (x - c) + d); }),
         {2, 1.5, 1, 0.5},
         {2, 3}},
    };
    // Also if x is a year, or very small. And whether the points are on such a curve or not: no
    // points can say what those numbers are.
    for (const auto& [formula, model, numbers, needless] : cases) {
        for (const Column& xs :
             {from_to(1, 8), from_to(1990, 2004, 2), from_to(0.001, 0.008, 0.001)}) {
            INFO(formula << " for x from " << xs.front() << " to " << xs.back());
            const Column on_it = values(model, numbers, xs);
            const Column beside = {1, 3.1, 5.2, 6.8, 9.1, 9.9, 12.5, 12.7};
            const Column constant(xs.size(), 5);
            for (const Column& y : {on_it, beside, constant}) {
                if (!std::isfinite(y.back())) continue;  // e^(k x) for a year
                INFO("y is " << y[0] << ", " << y[1] << ", " << y[2] << ", ...");
                const auto result = fit(model, Samples{.inputs = {xs}, .y = y});
                REQUIRE_FALSE(result.has_value());
                CHECK(result.error().reason == Reason::TooManyUnknowns);
                CHECK(result.error().unknowns == needless);
            }
        }
    }
}

TEST_CASE("Fit: numbers that the points do not say although they are on the curve") {
    const auto open = [](const Model& model, const Samples& samples) {
        const auto result = fit(model, samples);
        REQUIRE_FALSE(result.has_value());
        CHECK(result.error().reason == Reason::Undetermined);
        return result.error().unknowns;
    };
    // e^(-2000/b) is nothing for every b up to 57.
    const Model rising = model<2>([](Term x, Term a, Term b) { return a * (1 - exp(-x / b)); });
    CHECK(open(rising, curve(from_to(2000, 2010), [](double) { return 10; })) ==
          std::vector<std::size_t>{1});
    // A line has no corner. It can be at the first point, too.
    const Model corner =
        model<3>([](Term x, Term a, Term h, Term c) { return a * abs(x - h) + c; });
    CHECK(open(corner, curve(from_to(1, 8), [](double x) { return 5 * x - 3; })) ==
          std::vector<std::size_t>{1, 2});
    // Far away from its middle, an arctangent is a hyperbola.
    const Model arctangent =
        model<4>([](Term x, Term a, Term b, Term c, Term d) { return a * atan(b * (x - c)) + d; });
    const std::vector<std::size_t> far =
        open(arctangent,
             curve(from_to(2000, 2016, 2), [](double x) { return 0.5 * std::atan(3 * x) + 0.25; }));
    for (const std::size_t k : {0U, 1U, 3U}) CHECK(std::ranges::contains(far, k));
}

TEST_CASE("Fit: numbers that can be anything if y is always the same") {
    // 0 e^(k x) + y fits for every k, and so does a e^(0 x) + y - a for every a.
    const Model power_from =
        model<3>([](Term x, Term a, Term n, Term c) { return a * power(x, n) + c; });
    for (const double y : {1.0, 2.0, 5.0, 19.0, 8.96, 282.9, 4901.0, 6759.0, 0.6183, -3.0, 0.0}) {
        for (const Column& xs : {from_to(1, 6), from_to(0.5, 5.5), from_to(1, 2.25, 0.25)}) {
            INFO("y is always " << y << ", for x from " << xs.front() << " to " << xs.back());
            const Samples constant = curve(xs, [&](double) { return y; });
            for (const Model& model : {kGrowthFrom, power_from}) {
                const auto result = fit(model, constant);
                REQUIRE_FALSE(result.has_value());
                CHECK(result.error().reason == Reason::Undetermined);
                if (y != 0) CHECK(result.error().unknowns == std::vector<std::size_t>{0, 1, 2});
                CHECK(std::ranges::contains(result.error().unknowns, 1));
            }
            // These have one answer.
            check_numbers(found(kLine, constant), {0, y}, 1e-15);
            if (y != 0) check_numbers(found(kGrowth, constant), {y, 0}, 1e-15);
        }
    }
    // These have no number too many, although it looks like that next to the places that fit.
    const Model shifted_logarithm =
        model<3>([](Term x, Term a, Term b, Term c) { return a * ln(x - b) + c; });
    const Model shifted_root =
        model<3>([](Term x, Term a, Term b, Term c) { return a * sqrt(x - b) + c; });
    const Model corner =
        model<4>([](Term x, Term a, Term h, Term b, Term c) { return a * abs(x - h) + b * x + c; });
    int which = 0;
    for (const Model& model : {shifted_logarithm, shifted_root, corner, kWave}) {
        ++which;
        for (const double y : {5.0, 0.0}) {
            INFO("formula " << which << ", y is always " << y);
            CHECK(reason(model, curve(from_to(1, 6), [&](double) { return y; })) ==
                  Reason::Undetermined);
        }
    }
}

TEST_CASE("Fit: the best of several valleys") {
    // |x - h| fits well with h on either side of 7.5, and a little better on the right. The
    // numbers are from a calculation with fractions, for h between each two samples.
    const Model corner = model<3>(
        [](Term x, Term a, Term h, Term c) { return a * apply(Operation::Abs, x - h) + c; });
    const Fit fit = found(corner, points({{0, 18.86},
                                          {1.25, 14.83},
                                          {3.11, 5.23},
                                          {3.75, 1.04},
                                          {5, -6.3},
                                          {6.25, -12.22},
                                          {7.5, -16.55},
                                          {8.75, -12.15},
                                          {10.58, -2.93}}));
    check_numbers(fit, {4.986547776256648, 7.57715109312405, -17.951158323742142}, 1e-12);
    CHECK_THAT(fit.unexplained, WithinRel(0.005407995851792419, 1e-11));

    // A wave has a valley for each number of turns, and this one has only 8 samples.
    const Model damped = model<4>(
        [](Term x, Term a, Term k, Term w, Term p) { return a * exp(-k * x) * sin(w * x + p); });
    const auto swing = [](double x) { return 45 * std::exp(-0.03 * x) * std::sin(0.9 * x + 5); };
    check_numbers(found(damped, curve({0, 0.8, 1.25, 2.5, 2.7, 5, 7.5, 8.75}, swing)),
                  {45, 0.03, 0.9, 5 - 2 * std::numbers::pi}, 1e-11);
}

TEST_CASE("Fit: 0 is found as an answer") {
    // The best u² for these is below 0, so 0 is the best u. Next to it, u² does not change.
    const Model squares = model<2>([](Term x, Term u, Term a) { return power(u, 2) + 2 * a * x; });
    const Fit fit = found(squares, points({{0, -0.5}, {1, 4}, {2, 7.5}, {3, 12.5}, {4, 16}}));
    CHECK(fit.unknowns[0] == 0);
    CHECK_THAT(fit.unknowns[1], WithinRel(120.5 / 60, 1e-13));
    // The points do not go up or down.
    const Fit flat = found(kLine, curve(from_to(1, 6), [](double) { return 5; }));
    CHECK(flat.unknowns == Column{0, 5});
    CHECK(flat.unexplained == 0);
    // All y are the same, and the formula misses them: R² says nothing then.
    CHECK(std::isnan(found(kThroughZero, curve({1, 2, 3}, [](double) { return 5; })).unexplained));
}

TEST_CASE("Fit: a formula without any input") {
    // The best number is that for which the formula is the mean of all y.
    Model inverse;
    const std::size_t one = inverse.number(1);
    inverse.add(Operation::Divide, one, inverse.unknown(0));
    for (std::size_t count = 1; count <= 40; ++count) {
        Samples samples;
        for (std::size_t i = 0; i < count; ++i) samples.y.push_back(i % 2 == 0 ? 0.24 : 0.26);
        samples.rounding.assign(count, 1e-17);
        const double mean =
            (0.24 * static_cast<double>((count + 1) / 2) + 0.26 * static_cast<double>(count / 2)) /
            static_cast<double>(count);
        INFO(count << " samples");
        CHECK_THAT(found(inverse, samples).unknowns[0], WithinRel(1 / mean, 1e-13));
    }
}

TEST_CASE("Fit: of waves that fit equally well, the slowest") {
    // Between samples that all have the distance 30°, a wave can do 1, 2, 3 … whole turns more.
    constexpr double kDegree = std::numbers::pi / 180;
    const Model wave = model<4>(
        [](Term x, Term a, Term b, Term c, Term d) { return a * sin(kDegree * (b * x + c)) + d; });
    const Samples samples =
        points({{0, 1}, {30, 2.4}, {60, 3.5}, {90, 4.1}, {120, 3.4}, {150, 2.6}, {180, 0.9}});
    CHECK_THAT(std::fabs(found(wave, samples).unknowns[1]), WithinRel(1.014293633, 1e-9));

    const Model radians =
        model<4>([](Term x, Term a, Term b, Term c, Term d) { return a * sin(b * x + c) + d; });
    for (const double b : {0.3, 0.7, 1.5, 2.2, 2.9}) {
        const Fit fit =
            found(radians,
                  curve(from_to(0, 12), [b](double x) { return 3 * std::sin(b * x + 0.4) + 2; }));
        CHECK_THAT(std::fabs(fit.unknowns[1]), WithinRel(b, 1e-12));
        CHECK_THAT(std::fabs(fit.unknowns[0]), WithinRel(3, 1e-12));
    }
}

TEST_CASE("Fit: a wave without a phase, far away from x = 0") {
    // The b of sin(b x) also says where the wave is. For years, a b that is only a little different
    // puts it at another place, where it nearly fits, too.
    const Model sine = model<3>([](Term x, Term a, Term b, Term c) { return a * sin(b * x) + c; });
    const Model cosine = model<3>(
        [](Term x, Term a, Term t, Term c) { return a * cos(2 * std::numbers::pi * x / t) + c; });
    const Model tangent =
        model<3>([](Term x, Term a, Term b, Term c) { return a * tan(b * x) + c; });
    for (const Column& xs : {from_to(100, 110, 0.5), from_to(1990, 2026), from_to(2000, 2024, 2)}) {
        const double range = xs.back() - xs.front();
        for (const double turns : {0.6, 1.4, 2.3, 4.1}) {
            INFO(turns << " turns from " << xs.front() << " to " << xs.back());
            const double b = 2 * std::numbers::pi * turns / range;
            check_numbers(found(sine, curve(xs, [&](double x) { return 3 * std::sin(b * x) + 7; })),
                          {3, b, 7}, 1e-9);
            const double t = range / turns;
            const auto swing = [&](double x) {
                return 0.4 * std::cos(2 * std::numbers::pi * x / t) - 1;
            };
            check_numbers(found(cosine, curve(xs, swing)), {0.4, t, -1}, 1e-9);
        }
        const double b = 0.7 / range;
        check_numbers(found(tangent, curve(xs, [&](double x) { return 2 * std::tan(b * x) + 5; })),
                      {2, b, 5}, 1e-9);
    }
}

TEST_CASE("Fit: rounding must not look like a better fit") {
    // For a very large b, a (1 - e^(-x/b)) has steps, because 1 - e^(-x/b) has few digits left. By
    // chance they fit points with errors better than the curve that is meant.
    const Model rising = model<2>([](Term x, Term a, Term b) { return a * (1 - exp(-x / b)); });
    std::mt19937_64 random(test_seed(3));
    std::normal_distribution<> error(0, 1.2);
    int found_it = 0;
    for (int time = 0; time < 20; ++time) {
        Samples samples{.inputs = {from_to(0.2, 6, 0.2)}};
        for (const double x : samples.inputs[0]) {
            samples.y.push_back(27 * (1 - std::exp(-x / 2)) + error(random));
        }
        const auto result = fit(rising, samples);
        if (result && std::fabs(result->unknowns[0] - 27) < 5) ++found_it;
    }
    CHECK(found_it == 20);
}

TEST_CASE("Fit: how far y is rounded") {
    // 2^x at 0, 10^-7 and so on, as logarithms: most of the digits of y are lost, because the
    // numbers are next to 1. The line for them goes through all points all the same.
    Samples logarithms{.inputs = {{}}};
    for (int k = 0; k < 8; ++k) {
        const double x = 1e-7 * k;
        logarithms.inputs[0].push_back(x);
        logarithms.y.push_back(std::log(std::pow(2, x)));
    }
    CHECK(found(kLine, logarithms).unexplained > 0);
    logarithms.rounding.assign(8, std::numeric_limits<double>::epsilon());
    const Fit fit = found(kLine, logarithms);
    CHECK(fit.unexplained == 0);
    CHECK(fit.unknowns[1] == 0);
    CHECK_THAT(fit.unknowns[0], WithinRel(std::numbers::ln2, 1e-8));
}

TEST_CASE("Fit: many points, and in any order") {
    // 40 waves: with 3000 points, 6000 rates of the wave could be tried.
    const auto wave = [](double x) { return 3 * std::sin(25 * x + 1) + 4; };
    check_numbers(found(kWave, curve(from_to(0, 10, 1.0 / 300), wave)), {3, 25, 1, 4}, 1e-9);

    Samples samples = curve(from_to(1, 30), [](double x) {
        return 20 * std::exp(-x / 9) + 5 + 0.1 * std::sin(17 * x);
    });
    const Fit first = found(kGrowthFrom, samples);
    std::ranges::reverse(samples.inputs[0]);
    std::ranges::reverse(samples.y);
    check_numbers(found(kGrowthFrom, samples), first.unknowns, 1e-14);
}

TEST_CASE("Fit: points with errors, for many formulas") {
    // The formula that made the points cannot fit better than the one that is found.
    struct Example {
        std::string name;
        Model model;
        std::function<double(double, const Column&)> f;
        Column low;
        Column high;
    };
    const std::vector<Example> examples{
        {"a e^(k x) + c",
         kGrowthFrom,
         [](double x, const Column& u) { return u[0] * std::exp(u[1] * x) + u[2]; },
         {5, -0.6, -30},
         {40, -0.1, 30}},
        {"a x^n",
         model<2>([](Term x, Term a, Term n) { return a * power(x, n); }),
         [](double x, const Column& u) { return u[0] * std::pow(x, u[1]); },
         {1, -1.5},
         {30, 2.5}},
        {"c/(1 + a e^(-k x))",
         model<3>([](Term x, Term c, Term a, Term k) { return c / (1 + a * exp(-(k * x))); }),
         [](double x, const Column& u) { return u[0] / (1 + u[1] * std::exp(-u[2] * x)); },
         {10, 10, 0.6},
         {50, 80, 1.2}},
        {"a sin(b x + c) + d",
         kWave,
         [](double x, const Column& u) { return u[0] * std::sin(u[1] * x + u[2]) + u[3]; },
         {1, 0.5, -3, -9},
         {9, 2, 3, 9}},
    };
    std::mt19937_64 random(test_seed(1));
    for (const Example& example : examples) {
        for (int time = 0; time < 12; ++time) {
            INFO(example.name << ", time " << time);
            Column truth;
            for (std::size_t k = 0; k < example.low.size(); ++k) {
                truth.push_back(
                    std::uniform_real_distribution(example.low[k], example.high[k])(random));
            }
            Samples samples =
                curve(from_to(0.5, 10, 0.5), [&](double x) { return example.f(x, truth); });
            const auto [low, high] = std::ranges::minmax(samples.y);
            std::normal_distribution<> error(0, (high - low) / 50);
            double of_truth = 0;
            for (double& y : samples.y) {
                const double by = error(random);
                y += by;
                of_truth += by * by;
            }
            const Fit fit = found(example.model, samples);
            CHECK(sum_of_squares(fit, samples) <= of_truth);
            CHECK(sum_of_squares(fit, samples) >= of_truth / 10);
        }
    }
}

TEST_CASE("Fit: functions with 30 digits") {
    // Calculated with 150 digits, and written as the two parts of a Wide
    const auto check = [](Wide found, Wide expected) {
        const double difference = (found - expected).high;
        CAPTURE(found.high, found.low, expected.high, expected.low);
        CHECK(std::fabs(difference) <= 2e-30 * std::fabs(expected.high));
    };
    using namespace calc::stats;
    check(wide_exponential({0.5}), {1.6487212707001282, -4.731568479435833e-17});
    check(wide_exponential({-20.25}), {1.6052280551856116e-09, -3.657643988865463e-26});
    check(wide_exponential({100}), {2.6881171418161356e+43, -1.6101271449201627e+27});
    check(wide_logarithm({3}), {1.0986122886681098, -9.07129723500153e-17});
    check(wide_logarithm({1e10}), {23.025850929940457, -3.94399383981999e-16});
    check(wide_logarithm({0.75}), {-0.2876820724517809, -2.607160616442564e-17});
    check(wide_sine_cosine({1}).sine, {0.8414709848078965, 1.776845092935536e-18});
    check(wide_sine_cosine({1}).cosine, {0.5403023058681398, -4.760954612604417e-17});
    check(wide_sine_cosine({100}).sine, {-0.5063656411097588, -3.050947053792115e-18});
    check(wide_sine_cosine({100}).cosine, {0.8623188722876839, 4.334809858136501e-17});
    check(wide_arctangent({0.25}), {0.24497866312686414, 1.0698755618734451e-17});
    check(wide_arctangent({-5}), {-1.373400766945016, 3.3077103557695165e-17});
    check(wide_arcsine({0.25}), {0.25268025514207865, 6.584019697419058e-18});
    check(wide_arcsine({0.96875}), {1.3201406644587659, -5.237116460291012e-17});
    check(wide_power({2}, {0.5}), {1.4142135623730951, -9.667293313452913e-17});
    check(wide_power({1.75}, {3.25}), {6.164156526487372, 2.2980930672858984e-16});
    check(wide_power({0.75}, {20}), {0.0031712119389339932, 0});
    check(wide_power({-1.5}, {3}), {-3.375});
}
