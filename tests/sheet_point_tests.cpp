// Tests for the lines of a sheet that are points of the graph, such as (2, 3) and P = (2, 3) (step
// 22; docs/07-mac-app.md, section 3).

#include <catch2/catch_test_macros.hpp>
#include <cstddef>
#include <format>
#include <string>
#include <string_view>
#include <vector>

#include "calc/expr/trig.hpp"
#include "calc/sheet/completion.hpp"
#include "calc/sheet/editor.hpp"
#include "calc/sheet/formula.hpp"
#include "calc/sheet/sheet.hpp"
#include "calc_sheet.h"

using namespace calc;
using sheet::Line;
using sheet::LineKind;
using sheet::Sheet;

namespace {

using Texts = std::vector<std::string>;

// The last line: its points as "(2, 3)" with 6 digits, then what it shows, "= (√2, 3)", or what is
// wrong.
std::string last(const Texts& texts, expr::AngleMode angle_mode = expr::AngleMode::Radians) {
    const Sheet sheet(texts, angle_mode);
    const Line& line = sheet.lines().back();
    if (line.kind != LineKind::Points) {
        const std::string_view kind = line.kind == LineKind::Wrong        ? "wrong: "
                                      : line.kind == LineKind::Unfinished ? "unfinished: "
                                                                          : "something else";
        return std::string(kind) + line.problem.message;
    }
    CHECK((line.formula && line.problem.message.empty() && !line.value && !line.has_curve()));
    CHECK(!line.points.empty());
    std::string text = line.name + (line.name.empty() ? "" : " ");
    for (const sheet::Point& point : line.points) {
        text += std::format("({:.6g}, {:.6g})", point.x, point.y);
    }
    if (!line.result_text.empty()) text += " = " + line.result_text;
    return text;
}

}  // namespace

TEST_CASE("Points of a line: how they are written") {
    struct Example {
        std::string_view text;
        std::string_view line;
    };
    const Example examples[] = {
        {"(2, 3)", "(2, 3)"},
        {"(2,3)", "(2, 3)"},
        {"（2，3）", "(2, 3)"},
        {"(-2, +3)", "(-2, 3)"},
        {"(2, 3", "(2, 3)"},  // the App draws the ) too
        {"(1.5, 1e20)", "(1.5, 1e+20)"},
        {"P = (2, 3)", "P (2, 3)"},
        {"P(2, 3)", "P (2, 3)"},
        {"P_1 = (2, 3", "P1 (2, 3)"},
        {"p = (2, 3)", "p (2, 3)"},
        {"(1, 2), (3, 4)", "(1, 2)(3, 4)"},
        {"(1, 2), (3, 4), (5, 6", "(1, 2)(3, 4)(5, 6)"},
        {"(1,200)", "(1, 200)"},
        // Not finished
        {"(2,", "unfinished: Fill in the empty box"},
        {"(2, )", "unfinished: Fill in the empty box"},
        {"(, 3)", "unfinished: Fill in the empty box"},
        {"P(2,", "unfinished: Fill in the empty box"},
        {"(1, 2),", "unfinished: After the comma goes another point, as in (1, 2), (3, 4)"},
        {"(1, 2), (3", "unfinished: A point has two numbers, as in (2, 3)"},
        // Wrong
        {"(1, 2), 3", "wrong: After the comma goes another point, as in (1, 2), (3, 4)"},
        {"(1, 2), (3)", "wrong: A point has two numbers, as in (2, 3)"},
        {"(1, 2, 3)", "wrong: A point has two numbers, as in (2, 3). A list is written in [ ]"},
        {"P = (1, 2, 3)", "wrong: A point has two numbers, as in (2, 3). A list is written in [ ]"},
        {"(1, 2), (1, 2, 3)", "wrong: A point has two numbers, as in (2, 3)"},
        {"(1, 2)(3, 4)", "wrong: Write a comma between two points, as in (1, 2), (3, 4)"},
        {"(1, 2) (3, 4", "wrong: Write a comma between two points, as in (1, 2), (3, 4)"},
        {"(1, 2) (", "wrong: Write a comma between two points, as in (1, 2), (3, 4)"},
        {"(1, 2), (3, 4) + 5", "wrong: Write a comma between two points, as in (1, 2), (3, 4)"},
        {"P = (1, 2), (3, 4)", "wrong: A point with a name has a line of its own"},
        {"A(1, 2), B(3, 4)", "wrong: A point with a name has a line of its own"},
        {"(1, 2) + 3",
         "wrong: A point has a line of its own, as in P = (2, 3). A vector is written in [ ]"},
        {"2(1, 2)",
         "wrong: A point has a line of its own, as in P = (2, 3). A vector is written in [ ]"},
        {"((1, 2))",
         "wrong: A point has a line of its own, as in P = (2, 3). A vector is written in [ ]"},
        {"y = (1, 2)",
         "wrong: A point has a line of its own, as in P = (2, 3). A vector is written in [ ]"},
        {"(x, x^2)", "wrong: x has no value here. Use another letter, as in (a, a^2)"},
        {"(1/0, 2)", "wrong: Division by zero"},
        {"e = (1, 2)", "wrong: e already has a meaning, so it cannot be defined"},
        // Commas in numbers
        {"(1,000)", "wrong: Write numbers without commas"},
        {"(1,234,567)", "wrong: Write numbers without commas"},
        // Not a point
        {"f(2, 3)", "unfinished: f is not defined. Write f(x) = … on another line"},
        {"(2 + 3)", "something else"},
        {"2,5", "wrong: Write a point, not a comma"},
    };
    for (const Example& example : examples) {
        INFO("text: " << example.text);
        CHECK(last({std::string(example.text)}) == example.line);
    }
}

TEST_CASE("Points of a line: those that are finished are there while the next one is typed") {
    struct Example {
        std::vector<std::string> texts;
        std::size_t points;
    };
    const Example examples[] = {
        {{"(1, 2)"}, 1},
        {{"(1, 2),"}, 1},
        {{"(1, 2), ("}, 1},
        {{"(1, 2), (3"}, 1},
        {{"(1, 2), (3,"}, 1},
        {{"(1, 2), (3, 4"}, 2},
        {{"(1, 2), (3, 4) ("}, 1},
        {{"(1, 2), (3, 4), (5, 6 +"}, 2},
        {{"(1, 2), (x, 4)"}, 1},
        {{"(1, 2), (3, 4, 5)"}, 1},
        {{"a = 3", "(a, 2), (2a, 3), (a"}, 2},
        {{"P = (1, 2), "}, 1},
        {{"(1, 2), (1/0, 4), ("}, 0},
        {{"(b, 2), ("}, 0},
        {{"(1, "}, 0},
        {{"(1, 2) + 3"}, 0},
    };
    for (const Example& example : examples) {
        INFO(example.texts.back());
        const Sheet sheet(example.texts, expr::AngleMode::Radians);
        const Line& line = sheet.lines().back();
        CHECK(line.points.size() == example.points);
        if (line.kind == LineKind::Points) continue;
        CHECK((!line.problem.message.empty() && !line.formula && line.rows.empty()));
        // What is wrong is what was typed last, not a name in a point before it.
        CHECK(line.missing.empty());
    }
}

TEST_CASE("Points of a line: they are shown as they are typed") {
    struct Example {
        std::string_view text;
        std::string_view latex;
    };
    const Example examples[] = {
        {"(2,3", "(2, 3)"},
        {"P=(2, 3)", "P = (2, 3)"},
        {"P(2, 3)", "P(2, 3)"},
        {"P_1(2, 3)", "P_{1}(2, 3)"},
        {"(1/2,2),(pi,4)", "\\left( \\frac{1}{2}, 2 \\right), (\\pi, 4)"},
    };
    for (const Example& example : examples) {
        INFO("text: " << example.text);
        const Sheet sheet({std::string(example.text)}, expr::AngleMode::Radians);
        REQUIRE(sheet.lines()[0].formula);
        CHECK(latex(*sheet.lines()[0].formula) == example.latex);
    }
}

TEST_CASE("Points of a line: coordinates that are calculated") {
    // What the line says itself is not shown again.
    CHECK(last({"(2.0, 1.50)"}) == "(2, 1.5)");
    CHECK(last({"(1/2, 3)"}) == "(0.5, 3) = (0.5, 3)");
    CHECK(last({"(sqrt(2), 1/3)"}) == "(1.41421, 0.333333) = (1.414213562, 0.3333333333)");
    CHECK(last({"(cos(pi/6), sin(pi/6))"}) == "(0.866025, 0.5) = (√3/2, 1/2)");
    CHECK(last({"(e, 2/4)"}) == "(2.71828, 0.5) = (2.718281828, 1/2)");
    CHECK(last({"(0.5*3, 1/3)"}) == "(1.5, 0.333333) = (1.5, 0.3333333333)");
    CHECK(last({"(1, 2), (2, 2^2)"}) == "(1, 2)(2, 4) = (1, 2); (2, 4)");

    // They follow the other lines.
    CHECK(last({"a = 2", "f(x) = x^2", "(a, f(a))"}) == "(2, 4) = (2, 4)");
    CHECK(last({"a = -1", "f(x) = x^2", "P = (a, f(a))"}) == "P (-1, 1) = (-1, 1)");
    CHECK(last({"y = x^2", "(3, y(3))"}) == "(3, 9) = (3, 9)");
    CHECK(last({"(cos(60), 1)"}, expr::AngleMode::Degrees) == "(0.5, 1) = (1/2, 1)");

    // Whether another line can move them.
    const Sheet moved({"a = 2", "(a, 1)", "f(x) = x", "(1, f(2))", "(pi, 2^3), (1, 1)"},
                      expr::AngleMode::Radians);
    CHECK_FALSE(moved.lines()[1].constant);
    CHECK_FALSE(moved.lines()[3].constant);
    CHECK(moved.lines()[4].constant);

    // Exact, then decimals: both can be copied.
    const Sheet sheet({"(cos(pi/6), sin(pi/6))"}, expr::AngleMode::Radians);
    REQUIRE(sheet.lines()[0].rows.size() == 1);
    CHECK(sheet.lines()[0].rows[0].copies == Texts{"(√3/2, 1/2)", "(0.8660254038, 0.5)"});

    // A long list would push the other lines away.
    std::string many = "(1/2, 1)";
    for (int i = 0; i < 8; ++i) many += ", (1, 1)";
    const Sheet long_one({many}, expr::AngleMode::Radians);
    CHECK(long_one.lines()[0].points.size() == 9);
    CHECK(long_one.lines()[0].rows.empty());
}

TEST_CASE("Points of a line: names, and the other lines") {
    const Sheet missing({"(a, b^2)"}, expr::AngleMode::Radians);
    CHECK(missing.lines()[0].kind == LineKind::Unfinished);
    CHECK(missing.lines()[0].problem.message == "a and b are not defined");
    CHECK(missing.lines()[0].missing == Texts{"a", "b"});

    CHECK(last({"P = (1, 2)", "P(3, 4)"}) == "wrong: P is already defined in another line");
    CHECK(last({"P = 5", "P(3, 4)"}) == "wrong: P is already defined in another line");
    CHECK(last({"P = (1, 2)", "P + 1"}) ==
          "wrong: P is a point, which has no single value. For a vector, write P = [1, 2]");
    CHECK(last({"P( sqrt(2), 1/2 )", "Q = (P, 1)"}) ==
          "wrong: P is a point, which has no single value. For a vector, write P = [sqrt(2), 1/2]");
    CHECK(last({"P = (1.41421356, 1.73205081)", "2P"}) ==
          "wrong: P is a point, which has no single value. A vector is written in [ ]");
    CHECK(last({"P(x) = x^2", "P(2, 3)"}) == "wrong: P takes one value, as in P(2)");

    // The result above a line is the one of the line above the points.
    CHECK(Sheet({"5", "(1, 2)", "*2"}, expr::AngleMode::Radians).lines()[2].value == 10);

    // A point cannot be used in a line, so its name is not offered.
    const Sheet names({"Point = (1, 2)", "Points = 3", "Po"}, expr::AngleMode::Radians);
    sheet::Editor editor("Po");
    const std::vector<sheet::Completion> offered = completions(names, 2, editor).names;
    REQUIRE(offered.size() == 1);
    CHECK(offered[0].name == "Points");
}

TEST_CASE("Points of a line: an angle that was meant in degrees") {
    const Sheet sheet({"(cos(30), sin(30))"}, expr::AngleMode::Radians);
    REQUIRE(sheet.lines()[0].hint);
    CHECK(sheet.lines()[0].hint->message == "30 radians, not 30°");
    CHECK(sheet.lines()[0].hint->written == "(cos(30°), sin(30°))");
    CHECK(last({sheet.lines()[0].hint->written}) == "(0.866025, 0.5) = (√3/2, 1/2)");
    CHECK(sheet.uses_angles());
}

TEST_CASE("Points of a line: in the C interface") {
    const char* const texts[] = {"(1, 2), (3, 2^2)", "x + 1"};
    CalcSheet* const made = calc_sheet_create(texts, 2, false, nullptr, 0, nullptr);
    const CalcLine line = calc_sheet_line(made, 0);
    CHECK(line.kind == CalcLinePoints);
    REQUIRE(line.point_count == 2);
    CHECK((line.points[1].x == 3 && line.points[1].y == 4));
    REQUIRE(line.row_count == 2);
    CHECK(line.rows[1].text == std::string("(3, 4)"));
    CHECK(calc_sheet_line(made, 1).point_count == 0);
    calc_sheet_destroy(made);
}
