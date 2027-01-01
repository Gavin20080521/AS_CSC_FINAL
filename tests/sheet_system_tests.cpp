// Equations with x and y in the sheet of the Mac app, such as 2x + y = 5, which have a curve if y
// is only to the first power; and systems of equations, such as 2x + y = 5, x - y = 1. The rules
// are in docs/07-mac-app.md, section 3, step 23.

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <format>
#include <memory>
#include <numeric>
#include <random>
#include <string>
#include <string_view>
#include <vector>

#include "calc/sheet/formula.hpp"
#include "calc/sheet/sheet.hpp"
#include "elimination.hpp"
#include "quantity.hpp"
#include "ratio.hpp"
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

// ---- Systems of equations ----

TEST_CASE("System: the solution, exact where it can be") {
    struct Example {
        std::string text;
        std::string result;
        std::size_t joined;
    };
    const std::vector<Example> examples{
        {"2x + y = 5, x - y = 1", "x = 2, y = 1", 2},
        {"x/3 + y = 1, x - y = 1/7", "x = 6/7 ≈ 0.8571428571, y = 5/7 ≈ 0.7142857143", 2},
        {"x + y = sqrt(2), x - y = 0", "x = √2/2 ≈ 0.7071067812, y = √2/2 ≈ 0.7071067812", 2},
        {"0.5x + y = 3, x - y = 0", "x = 2, y = 2", 2},
        {"x + y = 2, 2x + 2y = 4", "Infinitely many solutions: x = 2 - y", 0},
        {"x + y + z = 6, x - y = 1", "Infinitely many solutions: x = 7/2 - z/2, y = 5/2 - z/2", 2},
        {"x + y = 1, x + y = 2", "No solution", 0},
    };
    for (const Example& example : examples) {
        CAPTURE(example.text);
        const Sheet sheet(Texts{example.text}, AngleMode::Radians);
        const Line& line = sheet.lines().front();
        CHECK(line.kind == LineKind::Equation);
        CHECK(line.problem.message.empty());
        CHECK(line.result_text == example.result);
        CHECK(line.joined == example.joined);
    }
}

TEST_CASE("System: what is wrong with it, or still missing") {
    struct Example {
        std::string text;
        LineKind kind;
        std::string message;
    };
    const std::vector<Example> examples{
        {"a = 2, b = 3", LineKind::Wrong, "Each name needs a line of its own"},
        {"x + y = 5, x", LineKind::Unfinished, "The second equation needs its ="},
        {"x + y = 1,000, x - y = 1", LineKind::Wrong, "Write numbers without commas"},
        {"x + y = 5, x - y = 1, x > 0", LineKind::Wrong,
         "More than one equation cannot have a range yet"},
        {"u + v = 5, uv = 6", LineKind::Wrong,
         "Unknowns are multiplied here, so these equations cannot be solved yet"},
        {"k = (2/(B k))', B = 3", LineKind::Wrong,
         "Unknowns are multiplied here, so these equations cannot be solved yet"},
        {"k x + y = 3, x - y = 1", LineKind::Unfinished, "k is not defined"},
        {"x/0 + y = 1, x - y = 1", LineKind::Wrong, "Division by zero"},
        {"x - y = 1, x + y/(x - x) = 2", LineKind::Wrong, "Division by zero, because x − x is 0"},
        {"x + y/(0.1*3 - 0.3) = 2, x = y", LineKind::Wrong, "This cannot be calculated accurately"},
    };
    for (const Example& example : examples) {
        CAPTURE(example.text);
        const Sheet sheet(Texts{example.text}, AngleMode::Radians);
        CHECK(sheet.lines().front().kind == example.kind);
        CHECK(with_spaces(sheet.lines().front().problem.message) == example.message);
    }
    // What is wrong is inside a function.
    CHECK(problem_of(last_line({"f(t) = t/0", "f(2) + y = 1, x - y = 1"})) ==
          "f(2): Division by zero [f(2)]");
    CHECK(problem_of(last_line({"f(t) = t/0", "f(x) + y = 1, x - y = 1"})) ==
          "Division by zero [f(x)]");
    CHECK(problem_of(last_line({"f(t) = t/0", "g(t) = f(t) + 1", "x - y = 1, x + 2g(y) = 1"})) ==
          "Division by zero [g(y)]");
}

namespace {

// "3x - y/2 = 7 + z", with some of the terms on the other side
std::string equation_of(const std::vector<std::int64_t>& factors, const Texts& names,
                        const Ratio& constant, std::mt19937& random) {
    std::array<std::string, 2> sides;
    const auto add = [](std::string& side, bool minus, const std::string& term) {
        side += side.empty() ? (minus ? "-" : "") : (minus ? " - " : " + ");
        side += term;
    };
    for (std::size_t k = 0; k < factors.size(); ++k) {
        if (factors[k] == 0) continue;
        const bool right = random() % 4 == 0;
        const std::int64_t size = std::abs(factors[k]);
        add(sides[right ? 1 : 0], (factors[k] < 0) != right,
            (size == 1 ? "" : std::to_string(size) + " ") + names[k]);
    }
    if (constant.above != 0 || sides[1].empty()) {
        add(sides[1], constant.above < 0, Ratio(std::abs(constant.above), constant.below).text());
    }
    if (sides[0].empty()) sides[0] = "0";
    return sides[0] + " = " + sides[1];
}

const std::vector<Texts> kUnknowns{{"x", "y"},
                                   {"x", "y", "z"},
                                   {"a", "b", "c", "d"},
                                   {"F1", "F2", "F3"},
                                   {"x1", "x2", "x3", "x4", "x5"},
                                   {"x", "y", "z", "u", "v", "w"}};

}  // namespace

TEST_CASE("System: random equations have the solution that they were made for") {
    std::mt19937 random(test_seed(20270102));
    const auto below = [&random](int n) {
        return static_cast<std::int64_t>(random() % unsigned(n));
    };
    int solved = 0;
    for (int round = 0; round < 400; ++round) {
        Texts names =
            kUnknowns[static_cast<std::size_t>(below(static_cast<int>(kUnknowns.size())))];
        const std::size_t n = names.size();
        std::vector<Ratio> solution;
        for (std::size_t k = 0; k < n; ++k) {
            constexpr std::array<std::int64_t, 8> kBelow{1, 1, 1, 2, 3, 4, 5, 7};
            solution.emplace_back(below(41) - 20, kBelow[static_cast<std::size_t>(below(8))]);
        }
        const std::int64_t largest = round % 3 == 0 ? 99 : 9;
        std::vector<std::vector<std::int64_t>> rows(n);
        for (auto& row : rows) {
            for (std::size_t k = 0; k < n; ++k) {
                const bool zero = below(5) == 0;
                row.push_back(zero ? 0 : below(static_cast<int>(2 * largest + 1)) - largest);
            }
        }
        if (determinant(rows) == 0) continue;
        std::string text;
        bool says_it_already = true;  // y = 1, x = 2
        for (const auto& row : rows) {
            Ratio constant = 0;
            for (std::size_t k = 0; k < n; ++k) constant = constant + Ratio(row[k]) * solution[k];
            text += (text.empty() ? "" : ", ") + equation_of(row, names, constant, random);
            says_it_already = says_it_already &&
                              std::ranges::count(row, 0) == std::ssize(row) - 1 &&
                              std::ranges::contains(row, 1);
        }
        INFO("line: " << text);
        const Line line = last_line({text});
        CHECK(problem_of(line).empty());
        if (line.rows.empty() && says_it_already) continue;
        REQUIRE(line.rows.size() == n);
        CHECK(line.joined == n);
        for (std::size_t k = 0; k < n; ++k) {
            const std::string start = names[k] + " = " + solution[k].text();
            const std::string shown = with_spaces(line.rows[k].text);
            INFO("solution: " << start << ", shown: " << shown);
            CHECK((shown == start || shown.starts_with(start + " = ") ||
                   shown.starts_with(start + " ≈ ")));
        }
        ++solved;
    }
    CHECK(solved > 300);
}

TEST_CASE("System: equations that say too little, or too much") {
    std::mt19937 random(test_seed(20270103));
    const auto below = [&random](int n) {
        return static_cast<std::int64_t>(random() % unsigned(n));
    };
    const Texts names{"a", "b", "c", "d"};
    int many = 0;
    for (int round = 0; round < 300; ++round) {
        const std::size_t n = names.size();
        // Two equations, and a third one that follows from them, or contradicts them
        std::vector<std::vector<std::int64_t>> rows(2);
        std::vector<std::int64_t> constants;
        for (auto& row : rows) {
            for (std::size_t k = 0; k < n; ++k) row.push_back(below(13) - 6);
            constants.push_back(below(41) - 20);
        }
        const std::int64_t p = 1 + below(4);
        const std::int64_t q = below(9) - 4;
        const bool contradicts = round % 3 == 0;
        std::vector<std::int64_t> third;
        for (std::size_t k = 0; k < n; ++k) third.push_back(p * rows[0][k] + q * rows[1][k]);
        const auto is_nothing = [](const std::vector<std::int64_t>& row) {
            return std::ranges::all_of(row, [](std::int64_t factor) { return factor == 0; });
        };
        if (std::ranges::any_of(rows, is_nothing)) continue;
        rows.push_back(third);
        constants.push_back(p * constants[0] + q * constants[1] + (contradicts ? 1 : 0));
        std::string text;
        Texts equations;
        for (std::size_t r = 0; r < rows.size(); ++r) {
            equations.push_back(equation_of(rows[r], names, constants[r], random));
            text += (text.empty() ? "" : ", ") + equations.back();
        }
        INFO("line: " << text);
        const Line line = last_line({text});
        CHECK(problem_of(line).empty());
        REQUIRE_FALSE(line.rows.empty());
        // The first two can contradict each other too, if one is a multiple of the other.
        if (line.rows[0].text == "No solution") {
            CHECK(line.rows.size() == 1);
            const bool alike = [&] {
                for (std::size_t i = 0; i < n; ++i) {
                    for (std::size_t k = 0; k < i; ++k) {
                        if (rows[0][i] * rows[1][k] != rows[0][k] * rows[1][i]) return false;
                    }
                }
                return true;
            }();
            CHECK((contradicts || alike));
            continue;
        }
        CHECK_FALSE(contradicts);
        // If only two of the names are in the equations, there can be one solution.
        const bool one = line.rows[0].text != "Infinitely many solutions";
        CHECK((!one || std::ranges::count_if(names, [&text](const std::string& name) {
                           return text.contains(name);
                       }) == 2));
        if (!one) ++many;
        // With any numbers for the others, the rows solve the equations. For the sheet that finds
        // that out, each row is a line of its own.
        Texts lines;
        Texts found;
        for (std::size_t r = one ? 0 : 1; r < line.rows.size(); ++r) {
            const std::string& row = line.rows[r].text;  // without "≈ 3.647058824" or "= -0.4"
            lines.push_back(row.substr(0, std::min(row.find(" ≈"), row.find(" = ", 4))));
            found.push_back(row.substr(0, 1));
        }
        for (const std::string& name : names) {
            if (std::ranges::contains(found, name)) continue;
            lines.push_back(std::format("{} = {}", name, below(19) - 9));
        }
        for (const std::string& equation : equations) {
            const std::size_t equals = equation.find(" = ");
            lines.push_back(
                std::format("{} - ({})", equation.substr(0, equals), equation.substr(equals + 3)));
        }
        const Sheet check = sheet_of(lines);
        for (std::size_t r = 0; r < equations.size(); ++r) {
            const Line& difference = check.lines()[lines.size() - equations.size() + r];
            INFO("check: " << difference.text << ", " << problem_of(difference));
            REQUIRE(difference.value);
            CHECK_THAT(*difference.value, WithinAbs(0, 1e-9));
        }
    }
    CHECK(many > 100);
}

// ---- How far the numbers stay exact ----

namespace {

using calc::sheet::Grid;
using calc::sheet::Quantity;
using calc::sheet::Reduced;
using calc::sheet::reduced;

// The numbers of `size` rows and columns, and beside them a 1 in each row for the inverse
Grid with_identity(std::size_t size, const std::vector<Quantity>& numbers) {
    Grid grid(size, 2 * size);
    for (std::size_t row = 0; row < size; ++row) {
        for (std::size_t column = 0; column < size; ++column) {
            grid.at(row, column) = numbers[row * size + column];
        }
        grid.at(row, size + row) = Quantity(1);
    }
    return grid;
}

}  // namespace

TEST_CASE("System: numbers below 100 stay exact up to 8 rows, and with two decimals up to 5") {
    std::mt19937 random(test_seed(20270104));
    struct Example {
        std::size_t size;
        std::int64_t below;  // of the fractions, such as 3.14 = 314/100
    };
    for (const auto& [size, below] : {Example{8, 1}, Example{5, 100}, Example{3, 100}}) {
        for (int round = 0; round < 40; ++round) {
            std::vector<Quantity> numbers;
            for (std::size_t k = 0; k < size * size; ++k) {
                const std::int64_t above =
                    static_cast<std::int64_t>(random()) % (200 * below - 1) + 1;
                numbers.push_back(Quantity::fraction(above - 100 * below, below));
            }
            const Reduced found = reduced(with_identity(size, numbers), size);
            CHECK(found.is_certain);
            REQUIRE(found.pivots.size() == size);
            CHECK(found.determinant.is_exact());
            CHECK_FALSE(found.determinant.is_zero());
            for (std::size_t row = 0; row < size; ++row) {
                for (std::size_t column = 0; column < size; ++column) {
                    CHECK(found.grid.at(row, size + column).is_exact());
                    Quantity sum;
                    for (std::size_t k = 0; k < size; ++k) {
                        sum = sum + numbers[row * size + k] * found.grid.at(k, size + column);
                    }
                    CHECK((sum - Quantity(row == column ? 1 : 0)).is_zero());
                }
            }
        }
    }
}

// The right numbers can be anywhere between a number less its error and the number plus its error.
// Here they are at the ends, where the changes of one number of the solution add up.
TEST_CASE("System: the error of a solution is as large as it can be, and not much larger") {
    std::mt19937_64 random(test_seed(20270105));
    std::uniform_real_distribution<double> any(-10, 10);
    constexpr double kError = 1e-9;  // so large that the solution never has 10 right digits
    for (std::size_t size = 2; size <= 9; ++size) {
        for (int round = 0; round < 12; ++round) {
            CAPTURE(size, round);
            Grid grid(size, size + 1);
            Grid right(size, 2 * size + 1);  // without errors, and with the inverse behind it
            for (std::size_t row = 0; row < size; ++row) {
                for (std::size_t column = 0; column <= size; ++column) {
                    const Quantity number = Quantity::of(any(random));
                    grid.at(row, column) = number.with_error(kError * std::fabs(number.value()));
                    right.at(row, column) = number.with_error(0);
                }
                right.at(row, size + 1 + row) = Quantity(1);
            }
            const Reduced found = reduced(grid, size);
            const Reduced exact = reduced(right, size);
            REQUIRE(found.pivots.size() == size);
            CHECK(found.is_certain);
            const std::size_t at = random() % size;
            for (std::size_t row = 0; row < size; ++row) {
                const bool is_up = exact.grid.at(at, size + 1 + row).value() > 0;
                for (std::size_t column = 0; column <= size; ++column) {
                    const double x = column == size ? 1 : -exact.grid.at(column, size).value();
                    const Quantity& number = grid.at(row, column);
                    const double change = (x > 0) == is_up ? number.error() : -number.error();
                    right.at(row, column) = Quantity::of(number.value() + change).with_error(0);
                }
            }
            const Reduced changed = reduced(right, size);
            const Quantity& solution = found.grid.at(at, size);
            const double difference =
                std::fabs((changed.grid.at(at, size) - exact.grid.at(at, size)).value());
            CHECK(difference <= solution.error() * 1.0001);
            CHECK(difference >= solution.error() * 0.9);
            CHECK(std::fabs((changed.determinant - exact.determinant).value()) <=
                  found.determinant.error() * 1.0001);
        }
    }
}

TEST_CASE("System: numbers such as √2 have enough digits for the inverse of 8 rows") {
    std::mt19937 random(test_seed(20270106));
    int accurate = 0;
    for (int round = 0; round < 40; ++round) {
        std::vector<Quantity> numbers;
        for (std::size_t k = 0; k < 64; ++k) {
            const double root = std::sqrt(static_cast<double>(random() % 99 + 1));
            numbers.push_back(Quantity::of(random() % 2 == 0 ? root : -root));
        }
        const Reduced found = reduced(with_identity(8, numbers), 8);
        REQUIRE(found.pivots.size() == 8);
        if (calc::sheet::are_accurate(found.grid.numbers)) ++accurate;
    }
    CHECK(accurate >= 36);  // of 40. With an error that grows in each step, it is about 20.
}
