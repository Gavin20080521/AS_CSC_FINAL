// Lists such as [3, 5, 8] in the sheet of the Mac app, columns of tables as lists, and the lines
// stats(v), histogram(v, 5) and boxplot(v). The rules are in docs/07-mac-app.md, section 3, step
// 23. The numbers were calculated by other means, with fractions where they are exact.

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <cstddef>
#include <format>
#include <iterator>
#include <memory>
#include <random>
#include <string>
#include <string_view>
#include <vector>

#include "calc/sheet/formula.hpp"
#include "calc/sheet/lists.hpp"
#include "calc/sheet/sheet.hpp"
#include "calc_sheet.h"
#include "seed.hpp"

namespace {

using calc::expr::AngleMode;
using calc::sheet::Line;
using calc::sheet::LineKind;
using calc::sheet::PlacedTable;
using calc::sheet::Sheet;
using calc::sheet::Statistic;
using calc::sheet::TypedColumn;
using calc::sheet::TypedTable;
using Texts = std::vector<std::string>;
using Columns = std::vector<TypedColumn>;

const Columns kTrolley{{"t (s)", {"0", "1", "2", "3", "4", "5"}},
                       {"v (m/s)", {"1", "3.1", "4.9", "7.2", "9.1", "10.8"}}};
const Columns kPairs{{"x", {"1", "2", "3", "4"}}, {"y", {"2", "4", "6", "9"}}};
const Columns kScores{
    {"score", {"72", "85", "64", "91", "77", "58", "69", "83", "75", "31", "88", "70",
               "66", "79", "74", "97", "61", "81", "73", "68", "76", "63", "78", "71"}}};
const Columns kTimes{{"time", {"12", "15", "11", "19", "14", "16", "13", "18", "17", "15"}},
                     {"f", {"1", "2", "3", "4", "5", "1", "1", "1", "1", "1"}}};

// A sheet with these tables above the lines. Line i of `lines` is line i + tables.size().
Sheet sheet_of(const Texts& lines, const std::vector<Columns>& tables = {}) {
    Texts texts(tables.size());
    texts.insert(texts.end(), lines.begin(), lines.end());
    std::vector<PlacedTable> placed;
    for (std::size_t i = 0; i < tables.size(); ++i) {
        placed.push_back({.line = i, .typed = std::make_shared<const TypedTable>(tables[i])});
    }
    return Sheet(texts, AngleMode::Radians, placed);
}

// What the user sees of a line: its result, or what is wrong with it, with [the part in red] and
// <what a click puts there>; and (the note in gray below it), with <what its button writes>.
std::string said(const Line& line) {
    std::string text = line.result_text;
    const auto add = [&text](const std::string& more) {
        if (!text.empty()) text += " ";
        text += more;
    };
    const auto& problem = line.problem;
    if (!problem.message.empty()) {
        add((line.kind == LineKind::Unfinished ? "unfinished: " : "wrong: ") + problem.message);
        if (problem.to > problem.from) {
            add("[" + line.text.substr(problem.from, problem.to - problem.from) + "]");
        }
        if (!problem.instead.empty()) add("<" + problem.instead + ">");
    }
    if (line.note) {
        add("(" + line.note->message + ")");
        if (!line.note->button.empty()) add("<" + line.note->written + ">");
    }
    return text;
}

struct Case {
    std::string line;
    std::string expected;
};

// Checks what each line says below `above`, in a sheet of its own.
void check(const Texts& above, const std::vector<Columns>& tables, const std::vector<Case>& cases) {
    for (const Case& test : cases) {
        CAPTURE(test.line);
        Texts lines = above;
        lines.push_back(test.line);
        CHECK(said(sheet_of(lines, tables).lines().back()) == test.expected);
    }
}
void check(const std::vector<Case>& cases) { check({}, {}, cases); }

// The rows of stats(v) or of a box plot: "n 4, mean 7.25, …"
std::string text_of(const std::vector<Statistic>& rows) {
    std::string text;
    for (const Statistic& row : rows) {
        if (!text.empty()) text += ", ";
        text += (row.label.empty() ? row.sign : row.label) + " " + row.text;
    }
    return text;
}
std::string statistics(const std::string& line, const std::vector<Columns>& tables = {}) {
    const Sheet sheet = sheet_of({line}, tables);
    const Line& last = sheet.lines().back();
    return last.statistics ? text_of(last.statistics->rows) : said(last);
}

// The bars of a histogram: "5 ≤ v < 10: 2, …"
std::string bars(const std::string& line, const std::vector<Columns>& tables = {}) {
    const Sheet sheet = sheet_of({line}, tables);
    const Line& last = sheet.lines().back();
    if (!last.histogram) return said(last);
    std::string text;
    for (std::size_t i = 0; i < last.histogram->histogram.bars.size(); ++i) {
        if (!text.empty()) text += ", ";
        text +=
            std::format("{}: {}", bar_text(*last.histogram, i), last.histogram->histogram.bars[i]);
    }
    return text;
}

// A box plot: "58 [67 73.5 80] 97, 31"
std::string box(const std::string& line, const std::vector<Columns>& tables = {}) {
    const Sheet sheet = sheet_of({line}, tables);
    const Line& last = sheet.lines().back();
    if (!last.box_plot) return said(last);
    const calc::stats::BoxPlot& plot = last.box_plot->box;
    std::string text = std::format("{} [{} {} {}] {}", plot.from, plot.quartiles.lower,
                                   plot.quartiles.median, plot.quartiles.upper, plot.to);
    for (const double outlier : plot.outliers) text += std::format(", {}", outlier);
    return text;
}

}  // namespace

TEST_CASE("List: numbers between [ and ]") {
    check({
        // What the line says already is not said again.
        {"[3, 5, 8]", ""},
        {"{3, 5, 8}", ""},
        {"L = [3, 5, 8]", ""},
        {"[3]", ""},
        {"[1, 2", ""},
        {"[]", "unfinished: Fill in the empty box"},
        {"[1, ]", "unfinished: Fill in the empty box"},
        {"[2 + 3, 2^3]", "[5, 8]"},
        {"[1/2, 1/3]", "[0.5, 0.3333333333]"},
        // Without the brackets, a button writes them.
        {"3, 5, 8", "wrong: A list is written in [ ] [3, 5, 8] <[3, 5, 8]>"},
        {"L = 3, 5", "wrong: A list is written in [ ] [3, 5] <[3, 5]>"},
        {"(3, 5, 8)",
         "wrong: A point has two numbers, as in (2, 3). A list is written in [ ] [(3, 5, 8)] "
         "<[3, 5, 8]>"},
        {"[[1, 2], [3, 4]]", "wrong: A list cannot have another list in it yet [[1, 2]]"},
    });
}

TEST_CASE("List: … stands for the numbers in between") {
    check({
        {"[1...10]", "[1, 2, 3, 4, 5, 6, 7, 8, 9, 10]"},
        {"[1, ..., 5]", "[1, 2, 3, 4, 5]"},
        {"[1, 2…5]", "[1, 2, 3, 4, 5]"},
        {"[5...1]", "[5, 4, 3, 2, 1]"},
        {"[1, 3, ..., 11]", "[1, 3, 5, 7, 9, 11]"},
        {"[1, 3, 5, ..., 11]", "[1, 3, 5, 7, 9, 11]"},
        {"[10, 7, ..., 0]", "[10, 7, 4, 1]"},
        {"[1, 1.3, ..., 2]", "[1, 1.3, 1.6, 1.9]"},
        {"[0, 0.1, ..., 0.5]", "[0, 0.1, 0.2, 0.3, 0.4, 0.5]"},
        {"[0, pi/3, ..., pi]", "[0, π/3, 2π/3, π]; ≈ [0, 1.047197551, 2.094395102, 3.141592654]"},
        {"[4...4]", "[4]"},
        {"sum([1...100])", "5050"},
        {"[1...10001]", "wrong: A list can have at most 10000 numbers [[1...10001]]"},
        {"[1, 2, 4, ..., 16]",
         "wrong: The numbers before ... have to go in equal steps, as in [1, 3, ..., 21] "
         "[[1, 2, 4, ..., 16]]"},
        {"[1, 1, ..., 5]", "wrong: The numbers before ... have to go up or down [[1, 1, ..., 5]]"},
    });
    // The last one is there although 0.1 is no exact number for a computer.
    const Sheet sheet = sheet_of({"[0, 0.1, ..., 999.9]"});
    REQUIRE(sheet.lines()[0].list);
    CHECK(sheet.lines()[0].list->numbers.size() == 10000);
    CHECK(sheet.lines()[0].list->numbers.back() == 999.9);
}

TEST_CASE("List: a calculation goes through all of its numbers") {
    check({"L = [3, 5, 8, 13]", "K = [1, 2, 3, 4]", "f(x) = x^2 + 1", "g(x) = sin(x)/x"}, {},
          {
              {"2L + 1", "[7, 11, 17, 27]"},
              {"-L", "[-3, -5, -8, -13]"},
              {"L^2", "[9, 25, 64, 169]"},
              {"2^K", "[2, 4, 8, 16]"},
              {"L K", "[3, 10, 24, 52]"},
              {"LK", "[3, 10, 24, 52]"},
              {"L/K", "[3, 5/2, 8/3, 13/4]; ≈ [3, 2.5, 2.666666667, 3.25]"},
              {"L - K", "[2, 3, 5, 9]"},
              {"|4 - L|", "[1, 1, 4, 9]"},
              {"K!", "[1, 2, 6, 24]"},
              {"4 nCr K", "[4, 6, 4, 1]"},
              {"sqrt(K)", "[1, √2, √3, 2]; ≈ [1, 1.414213562, 1.732050808, 2]"},
              {"f(L)", "[10, 26, 65, 170]"},
              {"f'(L)", "[6, 10, 16, 26]"},
              {"f(L)/L", "[10/3, 26/5, 65/8, 170/13]; ≈ [3.333333333, 5.2, 8.125, 13.07692308]"},
              {"max(L, 6)", "[6, 6, 8, 13]"},
              {"min(L, 2K + 4)", "[3, 5, 8, 12]"},
              {"L + [1, 2]", "wrong: L has 4 numbers, but the other list has 2 [L + [1, 2]]"},
              {"1/(L - 5)", "wrong: Division by zero, because L[2]\u00a0−\u00a05 is 0 [L - 5]"},
              {"1/(K - 1) + 1", "wrong: Division by zero, because K[1]\u00a0−\u00a01 is 0 [K - 1]"},
          });
}

TEST_CASE("List: what its numbers have in common") {
    check({"L = [3, 5, 8, 13]"}, {},
          {
              {"sum(L)", "29"},
              {"prod(L)", "1560"},
              {"count(L)", "4"},
              {"mean(L)", "29/4 = 7.25"},
              {"median(L)", "13/2 = 6.5"},
              {"min(L)", "3"},
              {"max(L)", "13"},
              {"Q1(L)", "4"},
              {"Q3(L)", "21/2 = 10.5"},
              {"stdev(L)", "√681/6 ≈ 4.34932945"},
              {"stdevp(L)", "√227/4 ≈ 3.766629793"},
              {"var(L)", "227/12 ≈ 18.91666667"},
              {"varp(L)", "227/16 = 14.1875"},
              {"mean(2L + 1)", "31/2 = 15.5"},
              {"mean(L)^2 - 1", "825/16 = 51.5625"},
              {"L - mean(L)", "[-17/4, -9/4, 3/4, 23/4]; = [-4.25, -2.25, 0.75, 5.75]"},
              {"sum((L - mean(L))^2)", "227/4 = 56.75"},
              {"sum(L - mean(L))", "0"},
              {"mean(L, L)", "267/29 ≈ 9.206896552"},
              // As others write them
              {"avg(L)", "29/4 = 7.25"},
              {"average(L)", "29/4 = 7.25"},
              {"dim(L)", "4"},
              {"product(L)", "1560"},
              {"stdDev(L)", "√681/6 ≈ 4.34932945"},
              {"variance(L)", "227/12 ≈ 18.91666667"},
          });
    check({
        {"mode([1, 2, 2, 3, 3])", "[2, 3]"},
        {"mode([1, 2, 2, 3])", "2"},
        {"Q1([1...7])", "2"},
        {"Q3([1...7])", "6"},
        {"mean(3, 5, 8)", "16/3 ≈ 5.333333333"},
        {"max(3, 5)", "5"},
        {"min(2 + 3, 4, 7)", "4"},
        {"mean([3, 5], [1, 2.5])", "4.428571429"},
        // No digits are lost, but what is only rounding is 0.
        {"sum([0.1, 0.2, -0.3])", "0"},
        {"sum([1, -1, 10^-15])", "1e-15"},
        {"sum([10^15, 1, -10^15])", "1"},
        {"sum(5)", "wrong: sum takes a list, as in sum([3, 5, 8]) [sum(5)]"},
        {"mean()", "unfinished: Fill in the empty box"},
        {"stdev([5])",
         "wrong: stdev needs two numbers or more. For all of a population, use stdevp "
         "[stdev([5])]"},
        {"mean([3, 5], [0, 0])", "wrong: This list has no numbers [mean([3, 5], [0, 0])]"},
        {"mean([3, 5], [1, -2])",
         "wrong: How often a number is there cannot be negative, but one is −2 "
         "[mean([3, 5], [1, -2])]"},
        {"median([3, 5], [1, 2.5])",
         "wrong: For median, how often a number is there has to be a whole number, but one is 2.5 "
         "[median([3, 5], [1, 2.5])]"},
    });
}

TEST_CASE("List: [ ] behind a list chooses from it") {
    check({"L = [3, 5, 8, 13]", "K = [1, 2, 3, 4]", "a = 2"}, {},
          {
              {"L[2]", "5"},
              {"L[a + 1]", "8"},
              {"L[2, 4]", "[5, 13]"},
              {"L[2...4]", "[5, 8, 13]"},
              {"L[K[3]]", "8"},
              {"(2L)[2]", "10"},
              {"L[2]^2", "25"},
              {"2L[2]", "10"},
              {"L[5]", "wrong: L has 4 numbers, so there is no number 5 [5]"},
              {"L[0]", "wrong: The number in [ ] has to be a whole number from 1, but it is 0 [0]"},
              {"L[1.5]",
               "wrong: The number in [ ] has to be a whole number from 1, but it is 1.5 [1.5]"},
              {"L[x]", "wrong: The number in [ ] cannot change with x [x]"},
              // Behind a number, [ ] is a factor, as ( ) is.
              {"2[3 + 1]", "8"},
              {"a[3, 5]", "[6, 10]"},
              {"a[3]^2", "18"},
              {"(a[3])^2", "36"},
              {"a[3]!", "12"},
              {"2^a[3]", "12"},
              {"2^(a[3])", "64"},
              {"a[3]^a[2]", "36"},
              {"L[2][3]^2", "45"},
              {"100[1 + 0.05/a]^(2a)", "110.3812891"},
              {"a[x - 1]^2 = 8", "x = -1; x = 3"},
          });
    const Sheet sheet = sheet_of({"a = 2", "y = a[x - 1]^2", "(a[3])^2"});
    CHECK(sheet.value_at(1, 4) == 18);
    CHECK(sheet.slope_at(1, 4) == 12);
    CHECK(latex(*sheet.lines()[2].formula) == "(a[3])^{2}");
}

TEST_CASE("List: long lists are cut short, and a copy has all of it") {
    check({
        {"[1...100]^2", "[1, 4, 9, 16, 25, 36, 49, 64, 81, …, 10000] (100 numbers)"},
        {"[1, 2, 3]/3", "[1/3, 2/3, 1]; ≈ [0.3333333333, 0.6666666667, 1]"},
        {"[1, 2, 3]/4", "[1/4, 1/2, 3/4] = [0.25, 0.5, 0.75]"},
        {"sin([1...10])", "≈ [0.8415, 0.9093, 0.1411, -0.7568, …, -0.544] (10 numbers)"},
    });
    const Sheet sheet = sheet_of({"[1...100]^2", "sin([1...10])"});
    REQUIRE(sheet.lines()[0].copies.size() == 1);
    CHECK(sheet.lines()[0].copies[0].ends_with(", 9604, 9801, 10000]"));
    CHECK(sheet.lines()[1].copies == Texts{"[0.8414709848, 0.9092974268, 0.1411200081, "
                                           "-0.7568024953, -0.9589242747, -0.2794154982, "
                                           "0.6569865987, 0.9893582466, 0.4121184852, "
                                           "-0.5440211109]"});
    // A copy can be typed again.
    for (const std::string line : {"[1, 2, 3]/3", "sqrt([1, 2, 3])", "[0, pi/3, ..., pi]"}) {
        const Sheet first = sheet_of({line});
        for (const std::string& copy : first.lines()[0].copies) {
            CAPTURE(copy);
            const Sheet again = sheet_of({copy});
            REQUIRE(again.lines()[0].list);
            const auto& numbers = again.lines()[0].list->numbers;
            const auto& before = first.lines()[0].list->numbers;
            REQUIRE(numbers.size() == before.size());
            for (std::size_t i = 0; i < numbers.size(); ++i) {
                CHECK(std::fabs(numbers[i] - before[i]) < 1e-9);
            }
        }
    }
}

TEST_CASE("List: [ ] as another kind of parentheses") {
    // The app writes 12/([2(1 + 2)]) when 12/[2(1 + 2)] is typed.
    check({"L = [4]", "f(x) = x^2"}, {},
          {
              {"12/[2(1 + 2)]", "2"},
              {"12/([2(1 + 2)])", "2"},
              {"2^([1 + 2])", "8"},
              {"√[3 + 1]", "2"},
              {"√([3 + 1])", "2"},
              {"|[2 - 5]|", "3"},
              {"abs([2 - 5])", "3"},
              {"([2 + 3])^2", "25"},
              {"1/([x - 1]) = 1/2", "x = 3"},
              {"∫([x - x^2], 0, 1)", "1/6 ≈ 0.1666666667"},
              {"∫([x - x^2] dx, 0, 1)", "1/6 ≈ 0.1666666667"},
              // Lists
              {"1/L", "[1/4] = [0.25]"},
              {"1/([2, 4])", "[1/2, 1/4] = [0.5, 0.25]"},
              {"√([4, 9])", "[2, 3]"},
              {"f([5])", "[25]"},
              {"mean([5])", "5"},
              {"count([5])", "1"},
              {"y = [x + 1]", "wrong: A list of curves cannot be drawn yet"},
          });
}

TEST_CASE("List: where only one number can be") {
    check({"L = [3, 5, 8]"}, {},
          {
              {"L x", "wrong: A list of curves cannot be drawn yet"},
              {"y = [1, 2]", "wrong: A list of curves cannot be drawn yet"},
              {"[1, 2] = [1, 2]", "wrong: This is a list, but here a single number is needed"},
              {"(L, 2)", "wrong: L is a list, but here a single number is needed"},
              {"∫(L, 0, 1)", "wrong: An integral cannot have a list in it yet [∫(L, 0, 1)]"},
              {"∫(x, 0, L)", "wrong: An integral cannot have a list in it yet [∫(x, 0, L)]"},
              {"stats(L) + 1", "wrong: stats( ) needs a line of its own [stats(L)]"},
              {"s = stats(L)", "wrong: stats( ) shows many numbers, so it cannot have a name"},
              // But what gives a number is fine there.
              {"∫(x sum(L), 0, 1)", "8"},
              {"x^2 = max(L) + 1", "x = -3; x = 3"},
              {"(mean(L), L[2])", "(16/3, 5)"},
          });
}

TEST_CASE("List: names that need each other have no value") {
    const Sheet sheet = sheet_of({"L = [M, 2]", "M = L[2] + sum(L)", "N = [N, 1]"});
    CHECK(said(sheet.lines()[0]) == "wrong: L and M need each other, so none has a value");
    CHECK(said(sheet.lines()[1]) == "wrong: L and M need each other, so none has a value");
    CHECK(said(sheet.lines()[2]).starts_with("wrong: N"));
    // The order of the lines does not matter.
    const Sheet later = sheet_of({"mean(L)", "L = 2K", "K = [1, 2, 3]"});
    CHECK(said(later.lines()[0]) == "4");
}

TEST_CASE("List: a column of a table is one") {
    check({}, {kTrolley},
          {
              {"v", "[1, 3.1, 4.9, 7.2, 9.1, 10.8]"},
              {"v/2", "[0.5, 1.55, 2.45, 3.6, 4.55, 5.4]"},
              {"mean(v)", "6.016666667"},
              {"sum(t v)", "124.9"},
              {"sum(tv)", "124.9"},
              {"v[2]", "3.1"},
              {"max(v) - min(v)", "9.8"},
              {"sum(v - mean(v))", "0"},
              // Most likely a curve is meant.
              {"4.9t^2", "[0, 4.9, 19.6, 44.1, 78.4, 122.5] (6 numbers, one for each t) <4.9x^2>"},
              {"y = mean(v) x", ""},
          });
    // The points and a curve of the same sheet
    check({"v = u + a t"}, {kTrolley},
          {
              {"v'(t)", "[1.98, 1.98, 1.98, 1.98, 1.98, 1.98] (6 numbers, one for each t) <v'(x)>"},
              {"sum(v - v(t))", "0"},
              {"mean(v) - v(mean(t))", "0"},
          });
    const Sheet curve = sheet_of({"y = mean(v) x", "g(x) = sum((v - x)^2)"}, {kTrolley});
    CHECK(curve.lines()[1].kind == LineKind::Curve);
    CHECK(std::fabs(curve.value_at(1, 3) - 18.05) < 1e-12);
    // Σ(v − x)² is the least at the mean, and its slope there is 0.
    CHECK(std::fabs(curve.slope_at(2, 36.1 / 6)) < 1e-12);
    CHECK(std::fabs(curve.slope_at(2, 0) + 2 * 36.1) < 1e-12);
}

TEST_CASE("List: derivatives of curves with lists") {
    const Texts above{"L = [3, 5, 8]", "K = [1, 2, 3]", "f(x) = sum(L x^K)",
                      "g(x) = sum((L - x)^2)", "h(x) = max(x, 2)"};
    check(above, {},
          {
              {"f'(x)", "sum(L K x^(K - 1))"},
              {"g'(x)", "sum(-2(L - x))"},
              {"g''(x)", "2count(L)"},
              {"h'(x)", "((x - 2)/|x - 2| + 1)/2"},
              {"max([x, 2])'", "((x - 2)/|x - 2| + 1)/2"},
              {"max([x^2])'", "2x"},
              {"sum([x, x^2])'", "sum([1, 2x])"},
              {"mean(L x)'", "mean(L)"},
              {"(L[2] x^2)'", "2L[2] x"},
              {"sum(x, x^2)'", "sum(1, 2x)"},
              {"max(L x)'", ""},  // a curve without a formula
              {"median([x, 2, 3])'",
               "wrong: median of a list with x in it cannot be calculated yet [median([x, 2, 3])]"},
          });
    // The slope is right, and what is shown, if there is a formula, has the same values.
    for (const std::string line :
         {"f(x)", "g(x)", "mean(sin(K x)/L)", "sum(L^x)", "max(x^2, 3x, 5)", "min([x, 4, x^2])",
          "sum(L x)/count(L) + mean(K)^x", "sum(|L - x|)", "sum(L[[1, 3]] x^2)", "max(L x^K)",
          "prod(L x + 1)", "min(L x, K x^2)[2]"}) {
        Texts lines = above;
        lines.push_back("c(x) = " + line);
        lines.push_back("c'(x)");
        const Sheet curve = sheet_of(lines);
        CAPTURE(line);
        const std::string formula = curve.lines().back().result_text;
        if (!formula.empty()) lines.back() = formula;
        const Sheet shown = sheet_of(lines);
        for (const double x : {0.7, 1.9, 3.3, 6.1}) {
            const double slope = curve.slope_at(above.size(), x);
            CHECK(std::isfinite(slope));
            CHECK(std::fabs(shown.value_at(above.size() + 1, x) - slope) <=
                  1e-9 * (1 + std::fabs(slope)));
            const double step = 1e-6;
            const double near =
                (curve.value_at(above.size(), x + step) - curve.value_at(above.size(), x - step)) /
                (2 * step);
            CHECK(std::fabs(near - slope) <= 1e-5 * (1 + std::fabs(slope)));
        }
    }
}

TEST_CASE("List: x and y are columns only inside of functions of lists") {
    check(
        {}, {kPairs},
        {
            {"mean(x)", "2.5"},
            {"sum(x*y)", "64"},
            {"sum(xy)", "64"},
            {"sum((x - mean(x))^2)", "5"},
            {"mean(y)^2", "27.5625"},
            {"max(x) x", ""},
            {"y - mean(y)", "unfinished: y can only be at the start of a line, as in y = x^2"},
            {"mean x", "wrong: mean takes a list, as in mean([3, 5, 8]) [mean]"},
            // r of the straight line that fits best
            {"sum((x - mean(x))(y - mean(y)))/((count(x) - 1) stdev(x) stdev(y))", "0.9943767127"},
        });
    CHECK(sheet_of({"x^2"}, {kPairs}).lines()[1].kind == LineKind::Curve);
    CHECK(sheet_of({"max(x, 2)"}, {kPairs}).lines()[1].kind == LineKind::Curve);
    check({"y = m x + b"}, {kPairs}, {{"sum((y - y(x))^2)", "0.3"}, {"sum(y - y(x))", "0"}});
}

TEST_CASE("List: columns of several tables") {
    const std::vector<Columns> tables{
        {{"t", {"1", "2", "3"}}, {"v", {"10", "20", "30"}}},
        {{"t", {"4", "5", "6"}}, {"w", {"1", "2", ""}}},
    };
    // The nearest table above that has all of the names
    check({}, tables,
          {
              {"mean(t)", "5"},
              {"mean(v)", "20"},
              {"sum(t v)", "140"},
              {"sum(t w)", "14"},
              {"w + 1", "[2, 3]"},
              {"count(w)", "2"},
              {"v w", "wrong: No table has both v and w [v w]"},
              {"w[3]", "wrong: w has 2 numbers, so there is no number 3 [3]"},
          });
    // A table has its own columns first, and they are lists there too.
    const Sheet sheet = sheet_of({}, {{{"v", {"1", "2", "6"}}, {"v - mean(v)"}, {"w = v/max(v)"}}});
    const auto& table = sheet.tables()[0];
    CHECK(table.cell(1, 0).text == "−2");
    CHECK(table.cell(1, 2).text == "3");
    CHECK(table.cell(2, 1).text == "0.333333");
    // Words and empty cells
    check({}, {{{"name", {"Ann", "Bob", "Cid"}}, {"score", {"31", "", "67"}}, {"empty", {"", ""}}}},
          {
              {"mean(score)", "49"},
              {"score/2", "[15.5, 33.5]"},
              {"score[2]", "wrong: score has no number in row 2 [2]"},
              {"mean(name)", "wrong: name has no numbers"},
              {"name", "wrong: name has no numbers"},
              {"mean(empty)", "wrong: empty has no numbers [mean(empty)]"},
              {"count(empty)", "0"},
              {"stats(name)", "wrong: name has no numbers"},
          });
}

// The scores and the times are those of the pictures that the rules were agreed on with.
TEST_CASE("Statistics: a line with everything about a column") {
    CHECK(statistics("stats([3, 5, 8, 13])") ==
          "n 4, mean 7.25, SD (sample) 4.34932945, SD (population) 3.766629793, sum 29, min 3, "
          "Q1 4, median 6.5, Q3 10.5, max 13");
    CHECK(statistics("stats(score)", {kScores}) ==
          "n 24, mean 72.91666667, SD (sample) 13.09137342, SD (population) 12.81573469, sum 1750, "
          "min 31, Q1 67, median 73.5, Q3 80, max 97");
    CHECK(statistics("stats(time, f)", {kTimes}) ==
          "n 20, mean 15, SD (sample) 2.752988806, SD (population) 2.683281573, sum 300, min 11, "
          "Q1 13.5, median 14.5, Q3 17.5, max 19");
    CHECK(statistics("stats([-5])") ==
          "n 1, mean −5, SD (sample) —, SD (population) 0, sum −5, min −5, Q1 −5, median −5, "
          "Q3 −5, max −5");
    CHECK(statistics("stats(3)") == "wrong: stats takes a list, as in stats([3, 5, 8]) [stats(3)]");
    const Sheet sheet = sheet_of({"stats(v)", "stats([-1/3, 0])"}, {kTrolley});
    const auto& column = sheet.lines()[1].statistics;
    REQUIRE(column);
    REQUIRE(column->rows.size() == 10);
    CHECK(column->table == 0U);
    CHECK(column->rows[0].sign == "n");
    CHECK(column->rows[1].sign == "x̄");
    CHECK(column->rows[1].copy == "6.016666667");
    CHECK(column->rows[2].sign == "s");
    CHECK(column->rows[3].sign == "σ");
    CHECK(column->rows[4].sign == "Σx");
    CHECK(column->rows[5].sign.empty());
    const auto& list = sheet.lines()[2].statistics;
    REQUIRE(list);
    CHECK(!list->table);
    CHECK(list->rows[5].text == "−0.3333333333");
    CHECK(list->rows[5].copy == "-0.3333333333");
}

TEST_CASE("Statistics: what the buttons write") {
    const Sheet sheet = sheet_of({"stats(v)", "stats(time, f)", "L = [3, 5]", "[3, 5]", "2L",
                                  "stats(L)", "stats(3, 5)", "2 + 3", "stats(score)"},
                                 {kTrolley, kTimes, kScores});
    const auto& s = sheet;
    CHECK(s.statistics_text(0, 0) == "stats(t)");
    CHECK(s.statistics_text(0, 1) == "stats(v)");
    CHECK(s.statistics_text(1, 0) == "stats(time, f)");
    CHECK(s.statistics_text(2, 0) == "stats(score)");
    CHECK(s.histogram_text(3) == "histogram(v, 2)");
    CHECK(s.box_plot_text(3) == "boxplot(v)");
    CHECK(s.histogram_text(4) == "histogram(time, f, 1)");
    CHECK(s.box_plot_text(4) == "boxplot(time, f)");
    CHECK(s.statistics_text(5) == "stats(L)");
    CHECK(s.statistics_text(6) == "stats([3, 5])");
    CHECK(s.statistics_text(7) == "stats(2L)");
    CHECK(s.histogram_text(8) == "histogram(L, 1)");
    CHECK(s.histogram_text(9) == "histogram([3, 5], 1)");
    CHECK(s.box_plot_text(9) == "boxplot([3, 5])");
    CHECK(s.statistics_text(10).empty());
    CHECK(s.histogram_text(10).empty());
    CHECK(s.box_plot_text(7).empty());
    CHECK(s.histogram_text(11) == "histogram(score, 5)");
    // Each of them can be typed.
    for (const std::string& line :
         {s.histogram_text(3), s.histogram_text(4), s.histogram_text(8), s.histogram_text(9),
          s.box_plot_text(4), s.box_plot_text(9), s.statistics_text(6), s.statistics_text(7)}) {
        CAPTURE(line);
        const Sheet below = sheet_of({"L = [3, 5]", line}, {kTrolley, kTimes});
        CHECK(below.lines().back().problem.message.empty());
    }
}

TEST_CASE("Statistics: which column says how often") {
    const auto counts = [](const std::string& heading, const Texts& cells) {
        const Sheet sheet = sheet_of({}, {{{"k", {"1", "2", "3"}}, {heading, cells}}});
        return sheet.is_frequency(0, 1);
    };
    CHECK(counts("f", {"4", "9", "6"}));
    CHECK(counts("freq", {"4", "0", "6"}));
    CHECK(counts("frequency", {"4", "9", ""}));
    CHECK(counts("Frequency", {"4", "9", "6"}));
    CHECK_FALSE(counts("n", {"4", "9", "6"}));
    CHECK_FALSE(counts("f (Hz)", {"4", "9", "6"}));  // of a wave
    CHECK_FALSE(counts("f", {"4", "9.5", "6"}));
    CHECK_FALSE(counts("f", {"4", "-9", "6"}));
    CHECK_FALSE(counts("f", {"", "", ""}));
    const Sheet sheet = sheet_of({}, {kTimes});
    CHECK_FALSE(sheet.is_frequency(0, 0));
    CHECK(sheet.statistics_text(0, 1) == "stats(f)");
}

TEST_CASE("Histogram: bars of a list") {
    CHECK(bars("histogram(v, 5)", {kTrolley}) == "0 ≤ v < 5: 3, 5 ≤ v < 10: 2, 10 ≤ v < 15: 1");
    CHECK(bars("histogram(2v, 10)", {kTrolley}) ==
          "0 ≤ 2v < 10: 3, 10 ≤ 2v < 20: 2, 20 ≤ 2v < 30: 1");
    CHECK(bars("histogram([1, 2, 2], 1)") == "1 ≤ x < 2: 1, 2 ≤ x < 3: 2");
    CHECK(bars("histogram([0.1, 0.3], 0.1)") ==
          "0.1 ≤ x < 0.2: 1, 0.2 ≤ x < 0.3: 0, 0.3 ≤ x < 0.4: 1");
    CHECK(bars("histogram([-1, 0], 1)") == "−1 ≤ x < 0: 1, 0 ≤ x < 1: 1");
    CHECK(bars("histogram(time, f, 5)", {kTimes}) == "10 ≤ time < 15: 10, 15 ≤ time < 20: 10");
    // Without a width it is a good one.
    CHECK(bars("histogram(v)", {kTrolley}).starts_with("0 ≤ v < 2: 1, 2 ≤ v < 4: 1"));
    CHECK(bars("histogram(v, 0)", {kTrolley}) ==
          "wrong: The width of the bars has to be greater than 0, but it is 0 [0] <2>");
    CHECK(bars("histogram(v, -1)", {kTrolley}) ==
          "wrong: The width of the bars has to be greater than 0, but it is −1 [-1] <2>");
    CHECK(bars("histogram(v, 0.001)", {kTrolley}) ==
          "wrong: There would be more than 1000 bars. A good width is 2 [0.001] <2>");
    CHECK(bars("histogram(v, 2, 3)", {kTrolley}) ==
          "wrong: histogram takes a list and the width of a bar, as in histogram(L, 5) "
          "[histogram(v, 2, 3)]");
    CHECK(bars("histogram(v, )", {kTrolley}) == "unfinished: Fill in the empty box");
    const Sheet sheet = sheet_of({"histogram(v, 5)", "histogram([1, 2])"}, {kTrolley});
    const auto& column = sheet.lines()[1].histogram;
    REQUIRE(column);
    CHECK(column->table == 0U);
    CHECK(column->count == 6);
    REQUIRE(column->label);
    CHECK(latex(*column->label) == "v");
    CHECK_FALSE(sheet.lines()[2].histogram->table);
    CHECK_FALSE(sheet.lines()[2].histogram->label);
}

TEST_CASE("Box plot: of a list") {
    CHECK(box("boxplot(score)", {kScores}) == "58 [67 73.5 80] 97, 31");
    CHECK(box("boxplot(time, f)", {kTimes}) == "11 [13.5 14.5 17.5] 19");
    CHECK(box("boxplot([1...7])") == "1 [2 4 6] 7");
    CHECK(box("boxplot(3)") ==
          "wrong: boxplot takes a list, as in boxplot([3, 5, 8]) [boxplot(3)]");
    const Sheet sheet = sheet_of({"boxplot(score)", "boxplot(score/2)"}, {kScores});
    const auto& plot = sheet.lines()[1].box_plot;
    REQUIRE(plot);
    CHECK(plot->count == 24);
    CHECK(plot->table == 0U);
    CHECK(text_of(plot->rows) == "min 31, Q1 67, median 73.5, Q3 80, max 97");
    REQUIRE(sheet.lines()[2].box_plot->label);
    CHECK(latex(*sheet.lines()[2].box_plot->label) == "\\frac{\\mathrm{score}}{2}");
}

// Σx² is 2 + 8 + 18 + … also where the list is as long as it can be, and calculated in one go.
TEST_CASE("List: ten thousand numbers") {
    check({
        {"sum([1...10000]^2)", "3.33383335e11"},
        {"mean([1...10000])", "10001/2 = 5000.5"},
        {"median([1...10000])", "10001/2 = 5000.5"},
        {"max([1...10000]/7)", "10000/7 ≈ 1428.571429"},
    });
    // A curve with a list in it is calculated for thousands of x.
    const Sheet sheet = sheet_of(
        {"L = [1...10000]", "sum(L x)", "histogram(L)", "f(x) = sum([1...1000] x)", "sum(L) x"});
    CHECK(said(sheet.lines()[1]) == "wrong: This takes too long to calculate [sum(L x)]");
    CHECK(sheet.lines()[2].histogram);
    CHECK(sheet.value_at(3, 2) == 1001000);
    CHECK(sheet.value_at(4, 2) == 100010000);
}

TEST_CASE("List: the C interface of the app") {
    const char* const texts[] = {"",           "stats(v)",       "histogram(v, 5)",
                                 "boxplot(v)", "L = [-3, 5, 8]", "2 + 3"};
    const CalcTypedColumn columns[] = {
        {"t", "0\n1\n2\n3\n4\n5"}, {"v", "1\n3.1\n4.9\n7.2\n9.1\n10.8"}, {"f", "1\n1\n1\n1\n1\n2"}};
    CalcTable* const table = calc_table_create(columns, std::size(columns), nullptr);
    const CalcPlacedTable placed{0, table};
    CalcSheet* const sheet = calc_sheet_create(texts, std::size(texts), false, &placed, 1, nullptr);
    calc_table_destroy(table);
    const CalcLine statistics = calc_sheet_line(sheet, 1);
    CHECK(statistics.kind == CalcLineStatistics);
    REQUIRE(statistics.statistics != nullptr);
    CHECK(statistics.statistics->count == 10);
    CHECK(statistics.statistics->first_count == 5);
    CHECK((statistics.statistics->has_table && statistics.statistics->table == 0));
    CHECK(statistics.statistics->rows[1].sign == std::string_view("x̄"));
    CHECK(statistics.statistics->rows[1].label == std::string_view("mean"));
    CHECK(statistics.statistics->rows[1].text == std::string_view("6.016666667"));
    CHECK((statistics.histogram == nullptr && statistics.box_plot == nullptr));
    const CalcLine histogram = calc_sheet_line(sheet, 2);
    CHECK(histogram.kind == CalcLineHistogram);
    REQUIRE(histogram.histogram != nullptr);
    CHECK(histogram.histogram->width == 5);
    CHECK(histogram.histogram->first == 0);
    REQUIRE(histogram.histogram->bar_count == 3);
    CHECK(histogram.histogram->bars[1] == 2);
    CHECK(histogram.histogram->count == 6);
    CHECK((histogram.histogram->has_table && histogram.histogram->label != nullptr));
    CHECK(calc_sheet_bar_text(sheet, 2, 1) == std::string_view("5 ≤ v < 10"));
    CHECK(calc_sheet_bar_text(sheet, 2, 3) == std::string_view(""));
    CHECK(calc_sheet_bar_text(sheet, 1, 0) == std::string_view(""));
    const CalcLine plot = calc_sheet_line(sheet, 3);
    CHECK(plot.kind == CalcLineBoxPlot);
    REQUIRE(plot.box_plot != nullptr);
    CHECK(plot.box_plot->from == 1);
    CHECK(plot.box_plot->lower == 3.1);
    CHECK(plot.box_plot->to == 10.8);
    CHECK(plot.box_plot->outlier_count == 0);
    CHECK(plot.box_plot->row_count == 5);
    const CalcLine list = calc_sheet_line(sheet, 4);
    CHECK(list.kind == CalcLineList);
    CHECK(list.row_count == 0);  // the line says it already
    // What the buttons write
    CHECK(calc_sheet_statistics_text(sheet, 0, 1) == std::string_view("stats(v, f)"));
    CHECK(calc_sheet_list_statistics_text(sheet, 4) == std::string_view("stats(L)"));
    CHECK(calc_sheet_list_statistics_text(sheet, 5) == std::string_view(""));
    CHECK(calc_sheet_histogram_text(sheet, 1) == std::string_view("histogram(v, 2)"));
    CHECK(calc_sheet_box_plot_text(sheet, 1) == std::string_view("boxplot(v)"));
    CHECK(calc_sheet_table(sheet, 0).columns[2].counts);
    CHECK_FALSE(calc_sheet_table(sheet, 0).columns[1].counts);
    // Some chosen cells
    const auto summary = [sheet](std::size_t from_column, std::size_t to_column,
                                 std::size_t from_row, std::size_t to_row) {
        const CalcStatistics all =
            calc_sheet_cells_summary(sheet, 0, from_column, to_column, from_row, to_row);
        std::string text;
        for (std::size_t i = 0; i < all.count; ++i) {
            text += std::format("{}{} {}", i > 0 ? ", " : "", all.rows[i].label, all.rows[i].text);
        }
        return text;
    };
    CHECK(summary(1, 1, 0, 1) == "count 2, sum 4.1, mean 2.05");
    CHECK(summary(0, 1, 4, 5) == "count 4, sum 28.9, mean 7.225");
    CHECK(summary(0, 0, 40, 50).empty());
    calc_sheet_destroy(sheet);
}

// The columns v and w, and lists with the same numbers, mean the same everywhere.
TEST_CASE("List: a column and a list with its numbers give the same") {
    std::mt19937 random(test_seed(3));
    std::uniform_int_distribution<int> any(-40, 40);
    std::uniform_int_distribution<int> length(2, 9);
    const Texts lines{"v",
                      "2v - 1",
                      "v w",
                      "sum(v w)",
                      "mean(v)",
                      "median(v)",
                      "mode(v)",
                      "stdev(v)",
                      "varp(w)",
                      "Q1(v) + Q3(w)",
                      "max(v, w)",
                      "min(v)",
                      "sum((v - mean(v))^2)",
                      "sum(|v|/(1 + w^2))",
                      "v[2]",
                      "count(v)",
                      "sum(v x)",
                      "stats(v)",
                      "histogram(v, 2)",
                      "boxplot(v)",
                      "∫(x sum(v), 0, 1)"};
    for (int round = 0; round < 60; ++round) {
        Columns columns{{"v", {}}, {"w", {}}};
        Texts lists;
        const int rows = length(random);
        for (TypedColumn& column : columns) {
            std::string list;
            for (int i = 0; i < rows; ++i) {
                column.cells.push_back(std::format("{:.2f}", any(random) / 4.0));
                list += (i > 0 ? ", " : "") + column.cells.back();
            }
            lists.push_back(column.heading + " = [" + list + "]");
        }
        const Sheet of_table = sheet_of(lines, {columns});
        Texts with_lists = lists;
        with_lists.insert(with_lists.end(), lines.begin(), lines.end());
        const Sheet of_lists = sheet_of(with_lists);
        for (std::size_t i = 0; i < lines.size(); ++i) {
            const Line& a = of_table.lines()[i + 1];
            const Line& b = of_lists.lines()[i + 2];
            INFO(lists[0] << ", " << lists[1] << ": " << lines[i]);
            REQUIRE(a.kind == b.kind);
            REQUIRE(a.problem.message == b.problem.message);
            if (i > 0) REQUIRE(a.result_text == b.result_text);
            REQUIRE((a.list != nullptr) == (b.list != nullptr));
            if (a.list) REQUIRE(a.list->numbers == b.list->numbers);
            if (a.has_curve()) REQUIRE(of_table.value_at(i + 1, 2) == of_lists.value_at(i + 2, 2));
        }
    }
}
