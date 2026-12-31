// Equations with x and y in the sheet of the Mac app, such as 2x + y = 5, which have a curve if y
// is only to the first power. The rules are in docs/07-mac-app.md, section 3, step 23.

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <cmath>
#include <cstddef>
#include <format>
#include <memory>
#include <random>
#include <string>
#include <string_view>
#include <vector>

#include "calc/sheet/formula.hpp"
#include "calc/sheet/sheet.hpp"
#include "seed.hpp"

namespace {

using calc::expr::AngleMode;
using calc::sheet::Line;
using calc::sheet::LineKind;
using calc::sheet::Sheet;
using calc::sheet::TypedColumn;
using calc::sheet::TypedTable;
using Catch::Matchers::WithinAbs;
using Catch::Matchers::WithinRel;
using Texts = std::vector<std::string>;

Sheet sheet_of(const Texts& lines, AngleMode angle_mode = AngleMode::Radians) {
    return Sheet(lines, angle_mode);
}
Line last_line(const Texts& lines) { return sheet_of(lines).lines().back(); }

// With a plain space for each one that does not break
std::string with_spaces(std::string text) {
    constexpr std::string_view kNoBreak = "\u00A0";
    for (std::size_t at = 0; (at = text.find(kNoBreak, at)) != std::string::npos; ++at) {
        text.replace(at, kNoBreak.size(), " ");
    }
    return text;
}

// What is wrong with a line, and [the part in red] of it
std::string problem_of(const Line& line) {
    std::string text = with_spaces(line.problem.message);
    if (line.problem.to > line.problem.from) {
        text +=
            " [" + line.text.substr(line.problem.from, line.problem.to - line.problem.from) + "]";
    }
    return text;
}

}  // namespace

// ---- Equations with x and y ----

TEST_CASE("Equation in y: it has a curve if y is only to the first power") {
    struct Example {
        Texts lines;
        std::string_view formula;  // its name on the graph is the equation as it was typed
        double at_two;             // the y at x = 2
    };
    const Example examples[] = {
        {{"2x + y = 5"}, "2x + y = 5", 1},
        {{"x y = 6"}, "xy = 6", 3},
        {{"xy = 6"}, "xy = 6", 3},  // and not a name xy
        {{"yx = 6"}, "yx = 6", 3},
        {{"x - y = 1"}, "x - y = 1", 1},
        {{"0 = x - y"}, "0 = x - y", 2},
        {{"x = 3y - 7"}, "x = 3y - 7", 3},
        {{"2y + 4 = x"}, "2y + 4 = x", -1},
        {{"y/3 + x = 1"}, "\\frac{y}{3} + x = 1", -3},
        {{"y/x = 4"}, "\\frac{y}{x} = 4", 8},
        {{"x^2 y - sqrt(2x) = 6"}, "x^{2}y - \\sqrt{2x} = 6", 2},
        {{"-(y - x)/2 = x"}, "\\frac{-(y - x)}{2} = x", -2},
        // y(x + 1) is a product, unless another line says what y is and this is no equation.
        {{"y(x + 1) = 9"}, "y(x + 1) = 9", 3},
        {{"y = x^2", "y(x + 1) = 9"}, "y(x + 1) = 9", 3},
        {{"x + y(3) = 8"}, "x + y \\cdot 3 = 8", 2},
        // y on both sides
        {{"y = 6 - x y"}, "y = 6 - xy", 2},
        {{"y = 2y - 3"}, "y = 2y - 3", 3},
        {{"x + y = 3y - x"}, "x + y = 3y - x", 2},
        // The other lines
        {{"a = 3", "a x + y = 8"}, "ax + y = 8", 2},
        {{"f(x) = x^2", "f(x) + y = 5"}, "f(x) + y = 5", 1},
        {{"L = [1, 2, 3]", "sum(L) y = 9x"}, "\\operatorname{sum}(L)\\,y = 9x", 3},
    };
    for (const Example& example : examples) {
        INFO("line: " << example.lines.back());
        const Sheet sheet = sheet_of(example.lines);
        const std::size_t i = example.lines.size() - 1;
        const Line& line = sheet.lines()[i];
        CHECK(line.kind == LineKind::Curve);
        CHECK(problem_of(line).empty());
        CHECK(line.result_text.empty());
        REQUIRE(line.formula);
        CHECK(latex(*line.formula) == example.formula);
        CHECK_THAT(sheet.value_at(i, 2), WithinRel(example.at_two, 1e-15));
        // Its buttons work as those of y = x^2 do.
        CHECK(sheet.derivative_text(i) == "y'");
        CHECK(sheet.integrand_text(i) == "y");
        CHECK(sheet.table_headings(i).x == "x");
        CHECK(sheet.table_headings(i).curve == "y(x)");
        Texts more = example.lines;
        more.insert(more.end(), {"y'", "y(2)", "∫(y, 2, 2.5)"});
        const Sheet after = sheet_of(more);
        CHECK(after.lines()[i + 1].has_curve());
        CHECK(after.value_at(i + 1, 2) == sheet.slope_at(i, 2));
        CHECK(after.lines()[i + 2].value == sheet.value_at(i, 2));
        CHECK(after.lines()[i + 3].value.has_value());
    }
    // A hole stays where the equation has one.
    CHECK(std::isnan(sheet_of({"(x - 1) y = x^2 - 1"}).value_at(0, 1)));
    CHECK_THAT(sheet_of({"(x - 1) y = x^2 - 1"}).value_at(0, 3), WithinRel(4.0, 1e-15));
    // Angles
    const Sheet degrees = sheet_of({"sin(x) + y = 1"}, AngleMode::Degrees);
    CHECK(degrees.uses_angles());
    CHECK_THAT(degrees.value_at(0, 30), WithinRel(0.5, 1e-15));
}

TEST_CASE("Equation in y: with a table, a line about its columns is a fit as before") {
    const auto table = std::make_shared<const TypedTable>(std::vector<TypedColumn>{
        {.heading = "x", .cells = {"1", "2", "3"}}, {.heading = "y", .cells = {"2", "4", "7"}}});
    const Sheet sheet({"", "2x + y = 5", "y = a x + b"}, AngleMode::Radians,
                      {{.line = 0, .typed = table}});
    CHECK(sheet.lines()[1].fit.has_value());
    CHECK(sheet.value_at(1, 2) == 1);
    CHECK(sheet.lines()[2].fit.has_value());
    CHECK(sheet.lines()[2].rows.size() == 2);
}

TEST_CASE("Equation in y: why there is no curve") {
    struct Example {
        Texts lines;
        std::string_view problem;
    };
    constexpr std::string_view kOnlyFirst =
        "Only equations with y to the first power can be drawn yet. Write it as y = …";
    const Example examples[] = {
        {{"x^2 + y^2 = 25"}, "y^2"},    {{"x = 3y^2"}, "y^2"},
        {{"y = x + y^2"}, "y^2"},       {{"x/y = 2"}, "x/y"},
        {{"x + |y| = 3"}, "|y|"},       {{"sin(y) = x"}, "sin(y)"},
        {{"y(x + y) = 3"}, "y(x + y)"}, {{"f(t) = 2t", "f(y) = x"}, "f(y)"},
        {{"2^y = x"}, "2^y"},
    };
    for (const Example& example : examples) {
        INFO("line: " << example.lines.back());
        const Line line = last_line(example.lines);
        CHECK(line.kind == LineKind::Wrong);
        CHECK(problem_of(line) == std::format("{} [{}]", kOnlyFirst, example.problem));
    }
    const Example others[] = {
        {{"x + y = y + 3"}, "y cancels out in this equation. Write it without y"},
        {{"y = x + y"}, "y cancels out in this equation. Write it without y"},
        {{"y = x^2", "y' + y = x"}, "An equation with both y and y' cannot be drawn yet"},
        {{"2x + y = 5, 0 <= x <= 3"},
         "A curve cannot have a range yet. Leave out what is after the comma"},
        {{"∫(t^2, 0, 1) + y = x"}, "An integral cannot be used in a curve yet"},
        {{"b = 0", "x + b y = 3"}, "Division by zero, because b is 0 [b]"},
        {{"L = [1, 2]", "L y = x"}, "A list of curves cannot be drawn yet"},
        // An unknown of its own
        {{"2y = 5"}, ""},
        {{"y^2 = 4"}, ""},
    };
    for (const Example& example : others) {
        INFO("line: " << example.lines.back());
        CHECK(problem_of(last_line(example.lines)) == example.problem);
    }
    CHECK(last_line({"2y = 5"}).result_text == "y = 5/2 = 2.5");
    // Letters without a value, as they are typed
    const Line letters = last_line({"a x + b y = c"});
    CHECK(problem_of(letters) == "a, b and c are not defined");
    CHECK(letters.missing == Texts{"a", "b", "c"});
}

TEST_CASE("Equation in y: at each point of the curve, both sides are the same") {
    constexpr std::array<std::string_view, 16> kParts{
        "y",  "x y", "2y", "y/3",     "(x + 4) y", "y (x^2 + 1)/2", "-(y - x)",  "a y",
        "3x", "x^2", "5",  "sqrt(x)", "2/x",       "sin(x) y",      "(y + a)/x", "e^x"};
    std::mt19937 random(test_seed(20261230));
    const auto below = [&random](std::size_t n) { return random() % n; };
    int curves = 0;
    for (int round = 0; round < 400; ++round) {
        std::array<std::string, 2> sides;
        for (std::string& side : sides) {
            const std::size_t parts = 1 + below(3);
            for (std::size_t k = 0; k < parts; ++k) {
                if (k > 0) side += below(2) == 0 ? " + " : " - ";
                side += kParts[below(kParts.size())];
            }
        }
        const std::string equation = sides[0] + " = " + sides[1];
        INFO("line: " << equation);
        const Sheet sheet = sheet_of({"a = 3", equation});
        const Line& line = sheet.lines()[1];
        const bool has_x = equation.find('x') != std::string::npos;
        const bool has_y = equation.find('y') != std::string::npos;
        if (!has_x || !has_y || !line.has_curve()) {
            // Without x it has solutions, and without y too; or y falls out.
            CHECK((!has_x || !has_y || problem_of(line).starts_with("y cancels out")));
            continue;
        }
        ++curves;
        for (const double x : {0.3, 1.0, 2.75, 7.5}) {
            const double y = sheet.value_at(1, x);
            if (!std::isfinite(y)) continue;
            // The sides with numbers: u for x, and v for y
            const auto with_numbers = [](std::string side) {
                std::ranges::replace(side, 'x', 'u');
                std::ranges::replace(side, 'y', 'v');
                return side;
            };
            const Sheet check =
                sheet_of({"a = 3", std::format("u = {}", x), std::format("v = {}", y),
                          with_numbers(sides[0]), with_numbers(sides[1])});
            const auto left = check.lines()[3].value;
            const auto right = check.lines()[4].value;
            REQUIRE((left && right));
            const double size = std::max({1.0, std::fabs(y) * 60, std::fabs(*left)});
            CHECK_THAT(*left, WithinAbs(*right, 1e-12 * size));
        }
    }
    CHECK(curves > 200);
}
