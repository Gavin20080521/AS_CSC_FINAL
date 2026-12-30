// Tests for the integrator of the Mac app's sheet (step 20). The rules are in docs/07-mac-app.md,
// section 3: an integral shows 10 digits, and all of them must be right; if they cannot be, the
// sheet says so instead of showing a wrong number.

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <format>
#include <limits>
#include <numbers>
#include <optional>
#include <random>
#include <string>
#include <string_view>
#include <vector>

#include "calc/sheet/integral.hpp"
#include "calc/sheet/places.hpp"
#include "calc/sheet/sheet.hpp"
#include "expression_of_x.hpp"
#include "seed.hpp"

using calc::expr::AngleMode;
using calc::sheet::Line;
using calc::sheet::Sheet;
using calc::sheet::special_places;

namespace {

constexpr double kPi = std::numbers::pi;
constexpr double kE = std::numbers::e;
constexpr double kLn2 = std::numbers::ln2;
constexpr double kEuler = std::numbers::egamma;
constexpr double kGauss = 1.7724538509055160273;    // √π
constexpr double kLemniscate = 2.6220575542921198;  // ∫(1/sqrt(1 - x^4), 0, 1) times 2
constexpr std::string_view kInfinite = "This integral is infinite";
constexpr std::string_view kInaccurate = "This integral cannot be calculated accurately";

// ∫(f, from, to), as they are typed in the sheet.
struct Integral {
    std::string f;
    std::string from;
    std::string to;
    double value = 0;  // calculated in another way: from a formula, or with 60 digits

    std::string text() const { return std::format("∫({}, {}, {})", f, from, to); }
    std::string other_way_round() const { return std::format("∫({}, {}, {})", f, to, from); }
};

// The first line of a sheet that says `text`.
Line line_of(const std::string& text) { return Sheet({text}, AngleMode::Radians).lines()[0]; }

// What that line shows: its value or its message.
std::string shown(const std::string& text) {
    const Line line = line_of(text);
    return line.value ? line.result_text : line.problem.message;
}

// The relative difference, or the difference itself near 0.
double difference(double found, double exact) {
    return exact == 0 ? std::fabs(found) : std::fabs(found - exact) / std::fabs(exact);
}

// All ten digits that are shown must be right.
void check(const Integral& integral) {
    INFO(integral.text());
    const Line line = line_of(integral.text());
    INFO(line.problem.message);
    REQUIRE(line.value.has_value());
    CHECK(difference(*line.value, integral.value) < 1e-11);
}

}  // namespace

TEST_CASE("Integral: all ten digits that are shown are right") {
    const Integral known[] = {
        {"x^2", "0", "1", 1.0 / 3},
        {"sin(x)", "0", "pi", 2},
        {"1/(1 + x^2)", "0", "1", kPi / 4},
        {"e^x", "0", "1", kE - 1},
        {"1/x", "1", "2", kLn2},
        {"x^3 - 3x", "-sqrt(3)", "0", 2.25},
        {"x^2 - 3x", "0", "2", -10.0 / 3},
        {"4.9t^2", "0", "2", 4.9 * 8 / 3},
        {"x^9", "0", "1", 0.1},
        {"x sin(x)", "0", "pi", kPi},
        {"cos(x)", "0", "pi/2", 1},
        {"tan(x)", "0", "1", -std::log(std::cos(1.0))},
        {"ln(x)/(1 + x^2)", "0", "5", -0.516819553811611},
        // Long ranges, and curves that wave many times
        {"x^2", "0", "10^6", 1e18 / 3},
        {"1/x", "1", "10^6", std::log(1e6)},
        {"1/(1 + x^2)", "-1000", "1000", 2 * std::atan(1000.0)},
        {"e^(-x^2)", "-10", "10", kGauss},
        {"sin(x)^2", "0", "100", 50 - std::sin(200.0) / 4},
        {"sin(10x)", "0", "10", (1 - std::cos(100.0)) / 10},
        {"sin(100x)", "0", "10", (1 - std::cos(1000.0)) / 100},
        {"sin(400x)", "0", "10", (1 - std::cos(4000.0)) / 400},
        {"sin(48x)", "0", "9.43", (1 - std::cos(48 * 9.43)) / 48},
        // Far from 0, x has fewer digits after the point.
        {"sin(x)^2", "10^6", "10^6 + 3", 1.5 - (std::sin(2000006.0) - std::sin(2000000.0)) / 4},
        // Ends where the curve has no value, or is infinite
        {"sqrt(x)", "0", "1", 2.0 / 3},
        {"1/sqrt(x)", "0", "1", 2},
        {"ln(x)", "0", "1", -1},
        {"ln(x)^2", "0", "1", 2},
        {"sqrt(1 - x^2)", "-1", "1", kPi / 2},
        {"1/sqrt(1 - x)", "0", "1", 2},
        {"1/sqrt(1 - x^2)", "0", "1", kPi / 2},
        {"x^-0.9", "0", "1", 10},
        {"x^-0.99", "0", "1", 100},
        {"cos(x)/sqrt(x)", "0", "1", 1.8090484758005441},
        {"e^(1/x)", "-1", "0", 0.14849550677592205},
        // Corners, jumps and holes inside
        {"|x - 1|", "0", "3", 2.5},
        {"|x - 1/3|", "0", "1", 5.0 / 18},
        {"|x|/x", "-1", "2", 1},
        {"|x - 1|/(x - 1) + |x - 2|/(x - 2)", "0", "3.5", 1},
        {"sin(x)/x", "-1", "1", 1.8921661407343660},
        {"1/sqrt(|x|)", "-1", "1", 4},
        {"1/sqrt(|x - 1/3|)", "0", "1", 2 * (std::sqrt(1.0 / 3) + std::sqrt(2.0 / 3))},
        // Zero
        {"sin(x)", "0", "2pi", 0},
        {"x^3", "-1", "1", 0},
        {"x", "0", "0", 0},
    };
    for (const Integral& integral : known) {
        check(integral);
        // The other way round, the value is the opposite.
        INFO(integral.other_way_round());
        const Line line = line_of(integral.text());
        const Line back = line_of(integral.other_way_round());
        REQUIRE(back.value.has_value());
        CHECK(*back.value == -*line.value);
        CHECK((back.integral->area == line.integral->area || std::isnan(line.integral->area)));
    }
}

// Next to such an end, 1 - x^2 or x - sin(x) is the small difference of two numbers. Calculated
// with 16 digits, it has only a few of them left, and the integral had a wrong 9th digit or no
// value. near.hpp keeps the digits.
TEST_CASE("Integral: next to a pole or a hole, no digits get lost") {
    const Integral known[] = {
        // Ends that no double is equal to: √2, π, 1/3, e
        {"1/sqrt(2 - x^2)", "0", "sqrt(2)", kPi / 2},
        {"1/sqrt(5 - x^2)", "-sqrt(5)", "sqrt(5)", kPi},
        {"1/sqrt(4x - x^2 - 3)", "1", "3", kPi},
        {"1/sqrt(|x^2 - 2|)", "0", "3", 2.95512601845168353560},
        {"1/sqrt(1 - 3x)", "0", "1/3", 2.0 / 3},
        {"1/sqrt(e^x - 1)", "0", "ln(2)", kPi / 2},
        {"1/(x sqrt(ln(x)))", "1", "e", 2},
        {"1/sqrt(sin(x))", "0", "pi", 2 * kLemniscate},
        {"1/sqrt(cos(x))", "0", "pi/2", kLemniscate},
        {"sqrt(tan(x))", "0", "pi/2", kPi / std::numbers::sqrt2},
        {"sin(x)/sqrt(1 + cos(x))", "0", "pi", 2 * std::numbers::sqrt2},
        {"ln(1 + cos(x))", "0", "pi", -kPi * kLn2},
        {"ln(ln(1/x))", "0", "1", -kEuler},
        {"1/sqrt(acos(x))", "0", "1", 1.09855277046433831373},
        // Powers that are whole at the end: 3^4 is 81, and e^(4 ln(3)) is not, for a double.
        {"1/sqrt(3^x - 81)", "4", "5", 0.193237035481204239},
        {"1/sqrt(10^x - 100)", "2", "3", 0.108490737319429382},
        // Holes at 0
        {"(1 - cos(x))/x^2", "0", "1", 0.486385376235322732},
        {"(x - sin(x))/x^3", "0", "1", 0.163928180521609619},
        {"(1 - sin(x)/x)/x^2", "0", "1", 0.163928180521609619},
        {"(e^x - 1 - x)/x^2", "0", "1", 0.599620322995358660},
        // An end that is typed next to the hole, to avoid it
        {"(1 - cos(x))/x^2", "10^(-6)", "1", 0.486384876235322732},
        {"(1 - cos(x))/x^2", "10^(-8)", "1", 0.486385371235322732},
        {"(x - sin(x))/x^3", "10^(-7)", "1", 0.163928163854942953},
        // Places where a part of the formula is 0 and turns around
        {"1/cbrt(x^2 - 2x + 1)", "0", "3", 3 + 3 * std::cbrt(2.0)},
        {"1/cbrt(x^3 - 3x + 2)", "1", "2", 2.02854029166423571},
        {"ln(x^2 - 2x + 1)", "0", "2", -4},
        {"sqrt(x^2 - 2x + 1)", "0", "3", 2.5},
    };
    for (const Integral& integral : known) check(integral);
    // With all the digits, π is recognized.
    CHECK(shown("∫(1/sqrt(1 - x^2), -1, 1)") == "π ≈ 3.141592654");
    CHECK(shown("∫(1/sqrt(2 - x^2), 0, sqrt(2))") == "π/2 ≈ 1.570796327");
    // In degrees, sin(180) is 0.
    const Sheet degrees({"∫(1/sqrt(sin(x)), 0, 180)"}, AngleMode::Degrees);
    REQUIRE(degrees.lines()[0].value.has_value());
    CHECK(difference(*degrees.lines()[0].value, 2 * kLemniscate * 180 / kPi) < 1e-11);
}

TEST_CASE("Integral: an infinite integral, and one with a gap, have no value") {
    struct Wrong {
        std::string text;
        std::string_view message;
    };
    const Wrong wrong[] = {
        {"∫(1/x, 0, 1)", kInfinite},
        {"∫(1/x, -1, 1)", kInfinite},
        {"∫(1/x^2, -1, 1)", kInfinite},
        {"∫(1/(x - 1/3), 0, 1)", kInfinite},
        {"∫(tan(x), 0, 2)", kInfinite},
        {"∫(e^(1/x), 0, 1)", kInfinite},
        {"∫(x^-1.5, 0, 1)", kInfinite},
        {"∫(1/sin(x), 1, pi)", kInfinite},
        {"∫(1/(x^2 - 2), 0, 2)", kInfinite},
        {"∫(sqrt(x), -1, 1)", "There is no value at x = −1, so this integral cannot be calculated"},
        {"∫(sqrt(x - 0.5), 0, 1)",
         "There is no value at x = 0, so this integral cannot be calculated"},
        {"∫(sqrt(-1 - x^2), 0, 1)",
         "There is no value at x = 0, so this integral cannot be calculated"},
        // The message names the letter that the integral is over.
        {"∫(sqrt(t), -1, 1)", "There is no value at t = −1, so this integral cannot be calculated"},
    };
    for (const Wrong& integral : wrong) {
        INFO(integral.text);
        const Line line = line_of(integral.text);
        CHECK_FALSE(line.value.has_value());
        CHECK(line.problem.message == integral.message);
    }
}

// 0.1*3 is a little more than 3/10, so √(3/10 - x) has no value there. That is only rounding: the
// integral is meant to go up to the end of the curve. A gap as wide as 10^-12 is meant to be one.
TEST_CASE("Integral: an end that rounding puts just outside the curve") {
    for (int k = 1; k <= 60; ++k) {
        const std::string end = std::format("a = 0.1*{}", k);
        INFO(end);
        const Sheet sheet({end, std::format("∫(sqrt({}/10 - x), 0, a)", k),
                           std::format("∫(ln(x - {}/10), a, a + 1)", k),
                           std::format("∫(sqrt({0} - x^2), -sqrt({0}), sqrt({0}))", k)},
                          AngleMode::Radians);
        const auto& lines = sheet.lines();
        for (const std::size_t i : {1U, 2U, 3U}) REQUIRE(lines[i].value.has_value());
        CHECK(difference(*lines[1].value, 2.0 / 3 * std::pow(k / 10.0, 1.5)) < 1e-11);
        CHECK(difference(*lines[2].value, -1) < 1e-11);
        CHECK(difference(*lines[3].value, k * kPi / 2) < 1e-11);
    }
    for (const std::string_view center : {"0.5", "0.50123"}) {
        for (const int power : {2, 6, 12, 18, 24}) {
            const std::string f = std::format("sqrt((x - {})^2 - 10^-{})", center, power);
            INFO(f);
            CHECK(shown(std::format("∫({}, 0, 1)", f)).starts_with("There is no value at x = "));
            CHECK(shown(std::format("∫({}, 1, 0)", f)).starts_with("There is no value at x = "));
        }
    }
}

TEST_CASE("Integral: both angle units, and from right to left") {
    for (const auto mode : {AngleMode::Radians, AngleMode::Degrees}) {
        const double unit = mode == AngleMode::Degrees ? 180 / kPi : 1;
        INFO("a radian is " << unit);
        const Sheet sheet({"∫(sin(x), 0, 180°)", "∫(10^160 sin(x), 180°, 0)", "∫(asin(x), 0, 1)",
                           "∫(asin(x), 1, 0)", "∫(tan(x), 0, 180°)"},
                          mode);
        const auto& lines = sheet.lines();
        for (const std::size_t i : {0U, 1U, 2U, 3U}) REQUIRE(lines[i].value.has_value());
        CHECK(difference(*lines[0].value, 2 * unit) < 1e-11);
        CHECK(difference(*lines[1].value, -2e160 * unit) < 1e-11);
        CHECK(difference(*lines[2].value, (kPi / 2 - 1) * unit) < 1e-11);
        CHECK(*lines[3].value == -*lines[2].value);
        CHECK(lines[4].problem.message == kInfinite);
    }
}

TEST_CASE("Integral: when the digits cannot all be right, it says so") {
    // Each of these is either right to 10 digits or refused: never a wrong number.
    const Integral hard[] = {
        {"1/(x ln(x)^2)", "0", "1/2", 1 / kLn2},
        {"sin(1/x)", "0", "1", 0.50406706190692837},
        {"sin(1000x)", "0", "10", (1 - std::cos(10000.0)) / 1000},
    };
    for (const Integral& integral : hard) {
        INFO(integral.text());
        const Line line = line_of(integral.text());
        if (line.value) {
            CHECK(difference(*line.value, integral.value) < 1e-11);
        } else {
            CHECK(line.problem.message == kInaccurate);
        }
    }
    // 1/(x ln(x)) is infinite at 0, but so slowly that it cannot be seen: it is refused anyway.
    const Line slow = line_of("∫(1/(x ln(x)), 0, 1/2)");
    CHECK_FALSE(slow.value.has_value());
    CHECK((slow.problem.message == kInaccurate || slow.problem.message == kInfinite));
    // With too few values of the curve allowed, an integral that waves fast cannot be done.
    const auto fast =
        calc::sheet::integrate(expression_of_x("sin(100x)"), AngleMode::Radians, 0, 10, "x", 2000);
    REQUIRE_FALSE(fast.has_value());
    CHECK(fast.error() == kInaccurate);
}

// 6.28 is almost 2π: the positive and the negative part are almost equal, and the difference of two
// numbers with 16 digits has fewer. Only those that are known are shown, here "5.07308662e-6".
TEST_CASE("Integral: a small difference of two areas shows the digits that are known") {
    struct Small {
        std::string text;
        double value;  // calculated with 60 digits
        int digits;    // so many of them are known, up to one more or less in the last one
    };
    const Small integrals[] = {
        {"∫(sin(x), 0, 6.28)", 5.07308662478879165e-6, 9},
        {"∫(cos(x), 0, 3.14159)", 2.65358979323534842e-6, 9},
        {"∫(sin(x), 0, 6.2832)", 1.07939485850078366e-10, 5},
        {"∫(x^3, -1, 1.0001)", 1.00015001000025e-4, 10},
        {"∫(sin(1.78x), 0, 10.6)", 9.55546029857343814e-5, 10},
    };
    for (const Small& integral : integrals) {
        INFO(integral.text);
        const std::string text = shown(integral.text);
        const std::string mantissa = text.substr(0, text.find('e'));
        const auto digits =
            mantissa.size() - std::min(mantissa.find_first_of("123456789"), mantissa.size());
        INFO(text);
        CHECK(static_cast<int>(digits) <= integral.digits + 1);  // with the point
        const double unit =
            std::pow(10, std::floor(std::log10(integral.value)) - integral.digits + 1);
        CHECK(std::fabs(std::stod(text) - integral.value) < 1.5 * unit);
    }
    CHECK(shown("∫(sin(x), 0, 6.283185307)") == "0");  // 1.6·10^-20
}

// The formula says where something can be too narrow to be seen in 1000 values.
TEST_CASE("Integral: the special places of a formula") {
    struct Example {
        std::string_view text;
        double from;
        double to;
        std::vector<double> places;
    };
    const Example examples[] = {
        // Nothing narrow can be in these.
        {"x^2 - 3x + 1", -10, 10, {}},
        {"sin(x) + sin(3x)/3", 0, 10, {}},
        {"e^(-x^2/2)", -5, 5, {}},
        {"1/(1 + x^2)", -5, 5, {}},
        // A spike where the exponent is highest
        {"e^(-(10^6 (x - 0.3))^2)", 0, 1, {0.3}},
        {"e^(-(x - 753)^2/50)", -1e6, 1e6, {0, 753}},
        // Where x is 0; x^2 - 6x turns around, or is 0; and x^2 - 6x + 8 is 0
        {"e^(-(1000 (x^2 - 6x + 8))^2)", -1e6, 1e6, {0, 2, 3, 4, 6}},
        // A corner, a pole, and an edge
        {"|x - 1/3|", 0, 1, {1.0 / 3}},
        {"1/(x^2 - 2)", 1, 2, {std::sqrt(2.0)}},
        {"x + sqrt(x - 1)", 0, 2, {1}},
        {"1/sin(x)", 1, 7, {kPi / 2, kPi, 3 * kPi / 2, 2 * kPi}},
    };
    for (const Example& example : examples) {
        INFO(example.text);
        const auto places = special_places(expression_of_x(example.text), AngleMode::Radians,
                                           example.from, example.to);
        REQUIRE(places.has_value());
        REQUIRE(places->size() == example.places.size());
        for (std::size_t i = 0; i < places->size(); ++i) {
            CHECK(std::fabs((*places)[i] - example.places[i]) <= 1e-15 * example.places[i]);
        }
    }
    // More than 1000 are too many.
    CHECK_FALSE(special_places(expression_of_x("|sin(x)|"), AngleMode::Radians, 0, 1e4));
}

// A spike can be much narrower than the distance between the places where the curve is looked at
// first. It is found all the same, because its formula says where it is.
TEST_CASE("Integral: a narrow spike is found wherever it is") {
    struct Spike {
        std::string text;
        std::string shown;
    };
    const Spike spikes[] = {
        // A bell between two of the 1000 places, 10^5 and 10^6 and 10^9 times narrower than 0 to 1
        {"∫(e^(-(10^5 (x - 0.3427238))^2), 0, 1)", "1.772453851e-5"},
        {"∫(e^(-(10^6 (x - 0.1671815))^2), 0, 1)", "1.772453851e-6"},
        {"∫(e^(-(10^9 (x - 0.1671815))^2), 0, 1)", "1.772453851e-9"},
        // On top of something larger, and two of them
        {"∫(1 + 10^6 e^(-(10^6 (x - 0.1671815))^2), 0, 1)", "2.772453851"},
        {"∫(e^(-(10^6 (x - 0.12345))^2) + e^(-(10^6 (x - 0.76543))^2), 0, 1)", "3.544907702e-6"},
        // Normal distributions, with a large number in place of ∞
        {"∫(e^(-(x - 753)^2/50)/(5 sqrt(2pi)), -10^6, 10^6)", "1"},
        {"∫(e^(-(x - 753)^2/50)/(5 sqrt(2pi)), 0, 10^9)", "1"},
        {"∫(e^(-(x - 753)^2/50)/(5 sqrt(2pi)), -10^99, 10^99)", "1"},
        {"∫(e^(-(x - 753)^2/50)/(5 sqrt(2pi)), 763, 10^99)", "0.02275013195"},
        {"∫(e^(-x^2/2)/sqrt(2pi), -10^99, 1.5)", "0.9331927987"},
        // 10!, and that divided by ln(2)^11; far away, e^(-x) and 2^(-x) are too small for a
        // double, and x^10 is very large.
        {"∫(x^10 e^(-x), 0, 10^30)", "3628800"},
        {"∫(2^(-x) x^10, 0, 10^30)", "204495126"},
        {"∫(x^2/10^x, 0, 200)", "0.1638260385"},
        {"∫(10^(-x) x^2, 0, 10^12)", "0.1638260385"},
        // The place is not written in the formula: it is where x^2 - 6x + 8 is 0, at 2 and 4, or
        // where it is lowest, at 3.
        {"∫(e^(-(1000 (x^2 - 6x + 8))^2), -10^6, 10^6)", "0.001772454183"},
        {"∫(e^(-1000 (x^2 - 6x + 8) - 1000), -10^6, 10^6)", "0.05604991216"},
        // No bell, but as narrow: 1/cosh^2, a box, and a step
        {"∫(1/(e^(10^6 (x - 0.1671815)) + e^(-10^6 (x - 0.1671815)))^2, 0.1671, 0.1673)", "5e-7"},
        {"∫((|x - 0.1671| - |x - 0.1672|)/10^-4 + 1, 0, 1)", "1.6657"},
        {"∫(2 + atan((x - 18874.0688)/0.00233), 0, 207818)", "682781.1098"},
        // A narrow hole
        {"∫(ln(|x - 2093.24894|), 0, 10262.5)", "79333.16687"},
        // Not infinite, though it looks like a pole from farther away
        {"∫(1/(1 + ((x - 5)/10^-9)^2), 0, 10)", "3.141592653e-9"},
        // Many of them: 30 bells, and 318 corners
        {"∫(e^(-(10^4 sin(x))^2), 1, 1 + 30pi)", "0.005317361566"},
        {"∫(|sin(x)|, 0, 1000)", "636.4376209"},
    };
    for (const Spike& spike : spikes) {
        INFO(spike.text);
        CHECK(shown(spike.text) == spike.shown);
    }
    // The formula of a function of the sheet, with another x
    const Sheet sheet({"f(t) = e^(-t^2)", "g(u) = f(10^6 (u - 0.1671815))", "∫(g(2x), 0, 1/2)"},
                      AngleMode::Radians);
    REQUIRE(sheet.lines()[2].value.has_value());
    CHECK(difference(*sheet.lines()[2].value, kGauss / 2e6) < 1e-11);
    // A narrow part without values is found too.
    CHECK(shown("∫(sqrt((x - 753)^2 - 1), -10^6, 10^6)") ==
          "There is no value at x = 752.5, so this integral cannot be calculated");
    CHECK(shown("∫(1/(x - 753), -10^6, 10^6)") == kInfinite);
    // Too many spikes to look at each of them. At 200 or 1000 places at equal distances, sin(x) is
    // the same everywhere here, as if there were none.
    CHECK(shown("∫(e^(-(10^4 sin(x))^2), 1, 1 + 400pi)") == kInaccurate);
    CHECK(shown("∫(e^(-(10^4 sin(x))^2), 1, 1 + 4000pi)") == kInaccurate);
    CHECK(shown("∫(e^(-(10^4 sin(1/x))^2), 0, 1)") == kInaccurate);  // infinitely many
}

TEST_CASE("Integral: a curve that waves many times") {
    // Smooth waves are no problem: these are as wide as the others.
    CHECK(shown("∫(sin(x)/x, 0, 10000)") == "1.570891545");
    CHECK(shown("∫(sin(x)^2, 1, 1 + 4000pi)").ends_with("6283.185307"));  // 2000π
    CHECK(shown("∫(x^2 sin(1/x), 0, 1)") == "0.2865295356");
    // Each of these has a corner or a spike in every wave, and the waves get shorter and shorter.
    CHECK(shown("∫(|sin(x^2)|, 0, 30)") == "18.85992082");
    CHECK(shown("∫(e^(-(1000 sin(x^9))^2), 0, 1.6)") == "0.45092404");
    CHECK(shown("∫(cos(x)^100000, 0.1, 100)") == "0.2457256781");
}

// Bells with random centers, 10 to 10^8 times narrower than the range, and normal distributions
// with large numbers in place of ∞.
TEST_CASE("Integral: random narrow bells") {
    std::mt19937 random(test_seed(20261223));
    std::uniform_real_distribution<double> center(0.05, 0.95);
    std::uniform_int_distribution<int> mean(-900, 900);
    std::uniform_int_distribution<int> deviation(1, 60);
    for (int power = 2; power <= 8; ++power) {
        for (int i = 0; i < 20; ++i) {
            check({std::format("e^(-(10^{} (x - {:.7f}))^2)", power, center(random)), "0", "1",
                   kGauss / std::pow(10, power)});
        }
    }
    for (const char* far : {"10^4", "10^5", "10^6", "10^9", "10^12", "10^30", "10^99"}) {
        for (int i = 0; i < 20; ++i) {
            const int m = mean(random);
            const int d = deviation(random);
            check({std::format("e^(-(x - ({}))^2/(2*{}^2))/({} sqrt(2pi))", m, d, d),
                   std::format("-{}", far), far, 1});
        }
    }
}

TEST_CASE("Integral: the area between the curve and the x axis") {
    const auto integral = [](const std::string& text) {
        const Line line = line_of(text);
        INFO(text << ": " << line.problem.message);
        REQUIRE(line.value.has_value());
        REQUIRE(line.integral.has_value());
        return line;
    };
    // Above the axis, the area is the value.
    const Line square = integral("∫(x^2, 0, 1)");
    CHECK(std::fabs(square.integral->area - 1.0 / 3) < 1e-15);
    CHECK_FALSE(square.integral->below);
    // Below it, the area counts too: sin from 0 to 2pi is 0, but its area is 4.
    const Line sine = integral("∫(sin(x), 0, 2pi)");
    CHECK(*sine.value == 0);
    CHECK(std::fabs(sine.integral->area - 4) < 1e-14);
    CHECK(sine.integral->below);
    const Line cube = integral("∫(x^3, -1, 1)");
    CHECK(std::fabs(cube.integral->area - 0.5) < 1e-15);
    CHECK(cube.integral->below);
    const Line log = integral("∫(ln(x), 0, 1)");
    CHECK(std::fabs(log.integral->area - 1) < 1e-14);
    CHECK(log.integral->below);
    // From right to left, the value is negative, but the area is not.
    const Line back = integral("∫(x, 1, 0)");
    CHECK(std::fabs(*back.value + 0.5) < 1e-15);
    CHECK(back.integral->area == -*back.value);
    CHECK_FALSE(back.integral->below);
    // It can cross the axis many times: |sin(100x)| from 0 to 10 has 318 arches.
    const Line waves = integral("∫(sin(100x), 0, 10)");
    CHECK(std::fabs(waves.integral->area - (6.36 + *waves.value)) < 1e-11);
    // But if it crosses too often to find each crossing, the area is not known.
    CHECK(std::isnan(integral("∫(sin(400x), 0, 10)").integral->area));
    // A curve that is 0 everywhere
    const Line zero = integral("∫(0x, 0, 1)");
    CHECK(*zero.value == 0);
    CHECK(zero.integral->area == 0);
}
