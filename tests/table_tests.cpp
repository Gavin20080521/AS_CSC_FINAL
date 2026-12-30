// Tests for tables of function values (step 16): the x values and the cells. Rules T2 and T3 in
// docs/01-requirements.md, section 3.9. The :table command itself is in repl_tests.cpp.

#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <cstddef>
#include <format>
#include <numbers>
#include <optional>
#include <random>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "calc/expr/error.hpp"
#include "calc/expr/evaluator.hpp"
#include "calc/expr/functions.hpp"
#include "calc/expr/limits.hpp"
#include "calc/expr/trig.hpp"
#include "calc/graph/table.hpp"
#include "calc/graph/x_values.hpp"
#include "seed.hpp"

using namespace calc;
using graph::Range;
using graph::Table;
using graph::x_value;
using graph::x_values;

namespace {

constexpr double kPi = std::numbers::pi;

// The x values of `range`, which must have some.
std::vector<double> x_of(const Range& range) {
    const auto x = x_values(range);
    INFO("from " << range.from << " to " << range.to.value_or(NAN) << " step " << range.step);
    if (!x) FAIL("unexpected error: " << x.error());
    return *x;
}

// Why `range` has no x values.
std::string problem_of(const Range& range) {
    const auto x = x_values(range);
    return x ? std::format("no problem: {} rows", x->size()) : x.error();
}

// The functions with these digits and texts: {{'1', "x^2-2"}} is Y1=x^2-2.
expr::Functions functions(const std::vector<std::pair<char, std::string>>& definitions) {
    expr::Functions all;
    for (const auto& [digit, text] : definitions) {
        expr::Result<expr::Function> function = expr::make_function(text);
        INFO("text: " << text);
        REQUIRE(function.has_value());
        all[digit] = std::move(*function);
    }
    return all;
}

// `term` written `count` times with + between, such as "x+x+x".
std::string sum(std::string_view term, int count) {
    std::string text(term);
    for (int i = 1; i < count; ++i) text += std::format("+{}", term);
    return text;
}

Table table_of(std::vector<double> x, std::string_view digits, const expr::Context& context) {
    expr::Result<Table> table = graph::make_table(std::move(x), digits, context);
    if (!table) FAIL("unexpected error: " << table.error().message);
    return std::move(*table);
}

}  // namespace

TEST_CASE("The x values of a table are the decimals that a person expects (T2)") {
    CHECK(x_of({-2, 2, 0.5}) == std::vector<double>{-2, -1.5, -1, -0.5, 0, 0.5, 1, 1.5, 2});
    // Each number here is the double nearest to the decimal. 0 + 3 * 0.1 is not 0.3, and
    // -0.3 + 3 * 0.1 is not 0.
    CHECK(x_of({0, 1, 0.1}) ==
          std::vector<double>{0, 0.1, 0.2, 0.3, 0.4, 0.5, 0.6, 0.7, 0.8, 0.9, 1});
    CHECK(x_of({-0.3, 0.3, 0.1}) == std::vector<double>{-0.3, -0.2, -0.1, 0, 0.1, 0.2, 0.3});
    CHECK(x_of({-0.35, 0, 0.1}) == std::vector<double>{-0.35, -0.25, -0.15, -0.05});
    CHECK(x_of({1.005, 1.02, 0.005}) == std::vector<double>{1.005, 1.01, 1.015, 1.02});
    CHECK(x_of({1e12 + 0.1, 1e12 + 0.4, 0.1}) ==
          std::vector<double>{1000000000000.1, 1000000000000.2, 1000000000000.3, 1000000000000.4});
    CHECK(x_of({0, 3e-12, 1e-12}) == std::vector<double>{0, 1e-12, 2e-12, 3e-12});
    CHECK(x_of({1e20, 1.3e20, 1e19}) == std::vector<double>{1e20, 1.1e20, 1.2e20, 1.3e20});

    // Many other decimals: a/10^places + i * b/10^places, written as one quotient.
    std::mt19937 random(test_seed(16));
    for (int n = 0; n < 2000; ++n) {
        const double power = std::pow(10, std::uniform_int_distribution(0, 6)(random));
        const int a = std::uniform_int_distribution(-100000, 100000)(random);
        const int b = std::uniform_int_distribution(1, 5000)(random);
        const int steps = std::uniform_int_distribution(0, 99)(random);
        const std::vector<double> x = x_of({a / power, (a + steps * b) / power, b / power});
        INFO("from " << a << "/" << power << ", step " << b << "/" << power);
        REQUIRE(x.size() == static_cast<std::size_t>(steps) + 1);
        for (int i = 0; i <= steps; ++i) {
            REQUIRE(x[static_cast<std::size_t>(i)] == (a + i * b) / power);
        }
    }
}

TEST_CASE("One x value far from the first one is as exact (T2)") {
    CHECK(x_value(0, 0.1, 3) == 0.3);
    CHECK(x_value(-0.3, 0.1, 3) == 0);
    CHECK(x_value(0, 0.001, 123456789) == 123456.789);  // more steps than a table has rows
    CHECK(x_value(5, 1.0 / 3, 2) == 17.0 / 3);
    CHECK(x_value(0, kPi / 6, 12) == 2 * kPi);
    CHECK(x_value(0.7, 0.1, 0) == 0.7);
    CHECK(x_value(1, std::numbers::sqrt2, 2) == 1 + 2 * std::numbers::sqrt2);
    for (const double step : {0.1, 1.0 / 7, kPi / 12}) {
        const std::vector<double> x = x_of({.from = -step * 50, .to = {}, .step = step});
        for (std::size_t i = 0; i < x.size(); ++i) {
            CHECK(x_value(-step * 50, step, static_cast<double>(i)) == x[i]);
        }
    }
}

TEST_CASE("The x values in steps of a fraction, or of a fraction of pi (T2)") {
    CHECK(x_of({-1, 1, 1.0 / 3}) ==
          std::vector<double>{-1, -2.0 / 3, -1.0 / 3, 0, 1.0 / 3, 2.0 / 3, 1});
    CHECK(x_of({-1, 1, 1.0 / 49})[49] == 0);  // -1 + 49 * (1.0 / 49) is -1.1e-16

    CHECK(x_of({-kPi, kPi, kPi / 2}) == std::vector<double>{-kPi, -kPi / 2, 0, kPi / 2, kPi});
    // In a table, sin(x) is 0 at every multiple of pi, and cos(x) half way between them. With
    // from + i * step, the rounding error of the step would grow, and 5 * 3 * (pi / 3) would
    // be too far from 5 * pi.
    for (const int parts : {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 12, 15, 18, 24, 36, 180}) {
        for (const int from : {0, -1, -2, -10, 3, -500}) {
            const std::vector<double> x =
                x_of({.from = from * kPi, .to = (from + 5) * kPi, .step = kPi / parts});
            INFO("from " << from << "*pi in steps of pi/" << parts);
            REQUIRE(x.size() == static_cast<std::size_t>(5 * parts) + 1);
            for (std::size_t i = 0; i < x.size(); ++i) {
                const std::size_t part = i % static_cast<std::size_t>(parts);
                if (part == 0) REQUIRE(expr::sine(x[i], expr::AngleMode::Radians) == 0);
                if (2 * part == static_cast<std::size_t>(parts)) {
                    REQUIRE(expr::cosine(x[i], expr::AngleMode::Radians) == 0);
                }
            }
        }
    }

    // The first and the last x are exactly the numbers that were typed, so that 1/(x+pi/13) is an
    // error there, too: pi/13 and 1/13*pi differ in the last digit.
    for (int parts = 1; parts <= 60; ++parts) {
        const double from = -kPi / parts;
        const double to = 5 * kPi / parts;
        const std::vector<double> x = x_of({from, to, kPi / parts});
        INFO("pi/" << parts);
        REQUIRE(x.size() == 7);
        CHECK(x.front() == from);
        CHECK(x[1] == 0);
        CHECK(x.back() == to);
    }

    // Any other step: from + i * step. The numbers typed stay as they are.
    const double root = std::sqrt(2.0);
    CHECK(x_of({0, 3, root}) == std::vector<double>{0, root, 2 * root});
    CHECK(x_of({root, 2 * root, 0.5}) == std::vector<double>{root, root + 0.5, root + 1});
    // The last x is not lost if the steps to it are 10.999999999999998, as for 1.1/0.1.
    for (int steps = 1; steps <= 200; ++steps) {
        const std::vector<double> x = x_of({0, steps * 0.1 * root, 0.1 * root});
        INFO(steps << " steps");
        CHECK(x.size() == static_cast<std::size_t>(steps) + 1);
        CHECK(x.back() == steps * 0.1 * root);
    }
}

TEST_CASE("Where a table ends, and its direction (T1)") {
    // Without `to`: 11 rows, up or down with the step, as on a TI-84 Plus CE.
    CHECK(x_of({}) == std::vector<double>{0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10});
    CHECK(x_of({.from = 2, .step = -1}) ==
          std::vector<double>{2, 1, 0, -1, -2, -3, -4, -5, -6, -7, -8});
    // With it, the direction is from `from` to `to`, whatever the sign of the step.
    CHECK(x_of({2, -2, 1}) == std::vector<double>{2, 1, 0, -1, -2});
    CHECK(x_of({2, -2, -1}) == std::vector<double>{2, 1, 0, -1, -2});
    CHECK(x_of({0, 2, -1}) == std::vector<double>{0, 1, 2});
    // `to` need not be on a row: the last x is the last one before it.
    CHECK(x_of({0, 1, 0.3}) == std::vector<double>{0, 0.3, 0.6, 0.9});
    CHECK(x_of({1, -1, 0.75}) == std::vector<double>{1, 0.25, -0.5});
    CHECK(x_of({0, 0.5, 1}) == std::vector<double>{0});
    CHECK(x_of({3, 3, 1}) == std::vector<double>{3});
    // 0.3 / 0.1 is 2.9999999999999996 in doubles, but 0.3 is the last x all the same.
    CHECK(x_of({0, 0.3, 0.1}).size() == 4);
    CHECK(x_of({0, 2 * kPi, kPi / 6}).size() == 13);
    CHECK(x_of({0, 2 * kPi, kPi / 6}).back() == 2 * kPi);
}

TEST_CASE("Ranges that have no table (T1)") {
    CHECK(problem_of({0, 1, 0}) == "The step cannot be 0");
    CHECK(problem_of({.step = 0}) == "The step cannot be 0");
    const std::string too_many =
        "Too many rows: a table has at most 1000 (use a larger step or a shorter range)";
    CHECK(x_of({0, 999, 1}).size() == 1000);
    CHECK(x_of({0, 999.5, 1}).size() == 1000);
    CHECK(problem_of({0, 1000, 1}) == too_many);
    CHECK(problem_of({0, 1, 1e-300}) == too_many);
    CHECK(problem_of({-1e308, 1e308, 1}) == too_many);
    // The largest numbers work, as long as each x is one.
    CHECK(x_of({-1e308, 1e308, 1e308}) == std::vector<double>{-1e308, 0, 1e308});
    CHECK(problem_of({.from = 1.7e308, .step = 1e307}) == "The x values become too large");
}

TEST_CASE("The value of a function at x is the same as in a line") {
    const expr::Context context{
        .ans = 4,
        .variables = {{'A', 3}},
        .functions =
            functions({{'1', "x^2-2"}, {'2', "2Y1(x+A)+Ans"}, {'3', "1/(x-1)"}, {'4', "Y3"}})};
    std::size_t calls = 0;
    CHECK(expr::evaluate_function('1', 3, context, calls) == 7);
    CHECK(calls == 1);
    CHECK(expr::evaluate_function('2', 1, context, calls) == 32);
    CHECK(calls == 3);  // Y2 and Y1: the count goes on
    const expr::Result<double> error = expr::evaluate_function('4', 1, context, calls);
    REQUIRE_FALSE(error.has_value());
    CHECK(error.error().message == "Division by zero");
    REQUIRE(error.error().in_function.has_value());
    CHECK(error.error().in_function->digit == '3');
    CHECK(error.error().in_function->x == 1);
}

TEST_CASE("A cell with no value does not matter to the other cells (T3)") {
    const expr::Context context{.functions =
                                    functions({{'1', "x^2-2"}, {'2', "1/x"}, {'3', "ln(x)"}})};
    const Table table = table_of({-1, 0, 2}, "213", context);
    CHECK(table.x == std::vector<double>{-1, 0, 2});
    REQUIRE(table.columns.size() == 3);
    CHECK(table.columns[0].digit == '2');  // in the order asked for
    CHECK(table.columns[1].digit == '1');
    for (const graph::Column& column : table.columns) {
        CHECK_FALSE(column.error.has_value());
        REQUIRE(column.cells.size() == 3);
    }
    CHECK(table.columns[0].cells[0] == -1);
    REQUIRE_FALSE(table.columns[0].cells[1].has_value());
    CHECK(table.columns[0].cells[1].error().kind == expr::ErrorKind::DivideByZero);
    CHECK(table.columns[0].cells[2] == 0.5);
    CHECK(table.columns[1].cells[1] == -2);
    CHECK_FALSE(table.columns[2].cells[0].has_value());
    CHECK_FALSE(table.columns[2].cells[1].has_value());
    CHECK(table.columns[2].cells[2] == std::log(2.0));
}

TEST_CASE("A function with a mistake in it has an error, and not cells (T3)") {
    const expr::Context context{
        .functions =
            functions({{'1', "x"}, {'4', "Y4(x)+1"}, {'7', "A*x"}, {'8', "1/x+B"}, {'9', "Y0+1"}})};
    const Table table = table_of({0, 1, 2}, "47891", context);
    REQUIRE(table.columns.size() == 5);
    const auto message = [&](std::size_t i) {
        const graph::Column& column = table.columns[i];
        CHECK(column.cells.empty());
        return column.error ? column.error->message : "no error";
    };
    CHECK(message(0) == "Circular reference: Y4 uses itself");
    CHECK(message(1) == "Unknown name 'A'");
    // For x = 0 it is a division by zero, which hides the unknown name.
    CHECK(message(2) == "Unknown name 'B'");
    CHECK(table.columns[2].error->in_function->x == 1);
    CHECK(message(3) == "Y0 is not defined (define it first, as in Y0=x^2)");
    // The function without a mistake is complete.
    CHECK_FALSE(table.columns[4].error.has_value());
    CHECK(table.columns[4].cells.size() == 3);
}

TEST_CASE("A table can only use functions so often") {
    // Y2 uses 100 functions: itself and 99 times Y1. So 1000 rows use 100000, the limit exactly.
    expr::Context context{.functions =
                              functions({{'1', "x"}, {'2', sum("Y1", 99)}, {'3', sum("Y2", 99)}})};
    const std::vector<double> x = x_of({0, 999, 1});
    CHECK(table_of(x, "2", context).columns[0].cells.back() == 99 * 999);
    const expr::Result<Table> one_more = graph::make_table(x, "21", context);
    REQUIRE_FALSE(one_more.has_value());
    CHECK(one_more.error().kind == expr::ErrorKind::Limit);
    CHECK(one_more.error().message ==
          "Too much to calculate: functions are used more than 100000 times in all");
    // One cell can use 10000 (N18). Y3 uses 9901, and Y4 twice as many: that is wrong with Y4, and
    // not with the table.
    context.functions['4'] = functions({{'4', "Y3+Y3"}}).at('4');
    const Table table = table_of({0, 1}, "43", context);
    REQUIRE(table.columns[0].error.has_value());
    CHECK(table.columns[0].error->message ==
          "Too much to calculate: functions are used more than 10000 times");
    CHECK(table.columns[1].cells.size() == 2);
}
