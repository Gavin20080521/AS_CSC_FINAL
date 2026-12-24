// Tests for the bounds of a formula's values over a piece of the x axis (step 20): they may be too
// wide, but a value that the formula has there must never be outside.

#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <numbers>
#include <string_view>

#include "calc/sheet/bounds.hpp"
#include "calc/sheet/evaluator.hpp"
#include "expression_of_x.hpp"

using calc::expr::AngleMode;
using calc::sheet::can_be_equal;
using calc::sheet::evaluate;
using calc::sheet::Expression;
using calc::sheet::has_no_gap;
using calc::sheet::Kind;
using calc::sheet::prepare;
using calc::sheet::Prepared;
using calc::sheet::Values;

TEST_CASE("Bounds: where two sides cannot be equal, and where they can") {
    struct Example {
        std::string_view left;
        std::string_view right;
        double from;
        double to;
        bool can;
    };
    const Example examples[] = {
        {"sin(x^2)", "10", -1e6, 1e6, false},
        {"sin(x^2)", "0.5", -1e6, 1e6, true},
        {"cos(x^2)", "2x", 1, 1000, false},
        {"cos(x^2)", "2x", 0, 1, true},
        {"e^x", "-1", -100, 100, false},
        {"ln(x)", "5", 0.1, 100, false},
        {"ln(x)", "5", 0.1, 200, true},
        {"1/(x - 3)", "0.001", 4, 900, false},
        {"1/(x - 3)", "0.001", 2, 1100, true},  // at 1003
        {"1/(x - 3)", "-0.001", 2, 900, false},
        {"1/(x - 3)", "-2", 2, 900, true},  // on the other side of the pole
        {"tan(x)", "5", 0, 1, false},
        {"tan(x)", "5", 1, 2, true},
        {"sqrt(x^2 + 9)", "2", -1e9, 1e9, false},
        {"abs(sin(x)) + 1", "0.5", -50, 50, false},
        {"x^(1/3)", "2", 0, 7, false},
        {"2^x", "1000", -5, 9, false},
        {"asin(x)", "2", -1, 1, false},
        // Where a side has no value, there is nothing to be equal to.
        {"sqrt(x)", "1", -9, -1, false},
        // For a double, 1 - 10^-20 is 1. But the sides are equal at 5·10^-21.
        {"x + sin(x)", "1 - (1 - 10^-20)", 1e-22, 1e-20, true},
        // log(1000) is 2.9999999999999996 for a double, and negative numbers have no such power.
        {"(x - 5)^(log(1000))", "-8", 0, 4, true},
        {"(x - 5)^(log(1000))", "3", 0, 4, false},
    };
    for (const Example& example : examples) {
        INFO(example.left << " = " << example.right << " from " << example.from << " to "
                          << example.to);
        CHECK(can_be_equal(expression_of_x(example.left), expression_of_x(example.right),
                           AngleMode::Radians, example.from, example.to) == example.can);
    }
    // In degrees, the sine goes up to 0.5 at 30.
    CHECK_FALSE(can_be_equal(expression_of_x("sin(x)"), expression_of_x("0.51"), AngleMode::Degrees,
                             0, 30));
    CHECK(can_be_equal(expression_of_x("sin(x)"), expression_of_x("0.51"), AngleMode::Degrees, 0,
                       31));
}

TEST_CASE("Bounds: where a curve has no pole and no gap") {
    struct Example {
        std::string_view text;
        double from;
        double to;
        bool none;
    };
    const Example examples[] = {
        {"x sin(x^3) - 5000", -100, 100, true},
        {"x sin(x)", -1e6, 1e6, true},
        {"1/(x^2 + 1)", -10, 10, true},
        {"tan(x)", 0, 1, true},
        {"tan(x)", 1, 2, false},
        {"1/sin(x)", 1, 2, true},
        {"1/sin(x)", -1, 1, false},
        {"sqrt(x)", 0, 1, true},
        {"sqrt(x)", -1, 1, false},
        {"ln(x)", 0.1, 1, true},
        {"ln(x)", 0, 1, false},
        {"asin(x)", 0, 2, false},
        {"e^x", 0, 700, true},
        {"e^x", 0, 1000, false},  // too large for a double
    };
    for (const Example& example : examples) {
        INFO(example.text << " from " << example.from << " to " << example.to);
        CHECK(has_no_gap(expression_of_x(example.text), AngleMode::Radians, example.from,
                         example.to) == example.none);
    }
}

TEST_CASE("Bounds: no value of a formula is outside") {
    const std::string_view formulas[] = {
        "x^2 - 3x",         "x^3 - x",          "1/x",         "1/(x^2 - 2)",  "sqrt(4 - x^2)",
        "ln(x + 1)",        "e^(-x^2)",         "x^(-3)",      "x^(2/3)",      "x^(1/4)",
        "sin(3x)",          "cos(x)^2",         "tan(x/2)",    "asin(x/5)",    "acos(cos(x))",
        "atan(1/x)",        "cbrt(x - 1)",      "abs(x - 2)",  "x^x",          "2^(1/x)",
        "sin(x)/x",         "x sin(1/x)",       "log(abs(x))", "root(x, 3)",   "sqrt(sin(x))",
        "(x - 1)/(x+1)",    "1/sin(x)",         "e^(tan(x))",  "(-2)^x",       "x - x",
        "-x^4 + 7",         "0.1^x + 10^x/7",   "ln(ln(x))",   "sin(cos(5x))", "x^2/(x - 1)^3",
        "x^(root(7^5, 5))", "x cos(0.02^(-4))", "(x^x)^(-2)",
    };
    const double starts[] = {-7, -1, -0.3, 0, 0.01, 1, std::numbers::pi, 40};
    const double widths[] = {1e-6, 0.01, 0.7, 3, 100};
    for (const AngleMode mode : {AngleMode::Radians, AngleMode::Degrees}) {
        for (const std::string_view text : formulas) {
            const Prepared f = expression_of_x(text);
            for (const double from : starts) {
                for (const double width : widths) {
                    const double to = from + width;
                    int outside = 0;
                    for (int i = 0; i <= 20; ++i) {
                        const auto y = evaluate(f, mode, from + width * i / 20);
                        if (!y || from + width * i / 20 > to) continue;
                        const Prepared value =
                            prepare(Expression{.kind = Kind::Number, .value = *y}, Values{});
                        if (!can_be_equal(f, value, mode, from, to)) ++outside;
                    }
                    INFO(text << " from " << from << " to " << to);
                    CHECK(outside == 0);
                }
            }
        }
    }
}
