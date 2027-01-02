// Tests for random variables in the sheet of the Mac app (step 23): X ~ N(100, 15), P(85 < X < 115)
// and P(X < a) = 0.95. The rules are in docs/07-mac-app.md, section 3. The numbers were calculated
// by other means: exactly, or with the standard library of Python.

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <cmath>
#include <cstddef>
#include <format>
#include <limits>
#include <memory>
#include <optional>
#include <random>
#include <string>
#include <string_view>
#include <vector>

#include "calc/expr/trig.hpp"
#include "calc/sheet/formula.hpp"
#include "calc/sheet/points.hpp"
#include "calc/sheet/sheet.hpp"
#include "calc/stats/distribution.hpp"
#include "calc_sheet.h"
#include "seed.hpp"

using namespace calc;
using Catch::Matchers::WithinRel;
using sheet::Line;
using sheet::LineKind;
using sheet::Sheet;
using stats::DistributionKind;

namespace {

using Texts = std::vector<std::string>;

Sheet sheet_of(const Texts& texts) { return Sheet(texts, expr::AngleMode::Radians); }

// What the user sees of a line: its result, or what is wrong with it; the note in gray below it,
// and [what a click on a button would make of it, or add].
std::string said(const Line& line) {
    std::string text = line.result_text;
    const auto add = [&text](const std::string& more) {
        if (!text.empty()) text += " ";
        text += more;
    };
    if (!line.problem.message.empty()) {
        add((line.kind == LineKind::Unfinished ? "unfinished: " : "wrong: ") +
            line.problem.message);
    }
    if (line.note) {
        add("(" + line.note->message + ")");
        if (!line.note->button.empty()) {
            add("[" + line.note->button + ": " + line.note->written + "]");
        }
    }
    if (!line.added.empty()) add("[Add " + line.added + "]");
    return text;
}

std::vector<std::string> said(const Texts& texts) {
    std::vector<std::string> all;
    const Sheet sheet = sheet_of(texts);
    for (const Line& line : sheet.lines()) all.push_back(said(line));
    return all;
}

// What the last of these lines says.
std::string last_said(const Texts& texts) { return said(texts).back(); }

// The part that the graph shades for the last line, as "85 < X < 115", "X <= 3", "X = 3" or "not
// X = 0"; with the text of each number that can be dragged, as in "85 < X < 115, drags 85 and 115".
std::string shaded(const Texts& texts) {
    const Sheet sheet = sheet_of(texts);
    const Line& line = sheet.lines().back();
    if (!line.probability) return "";
    const sheet::LineProbability& p = *line.probability;
    std::string text = p.outside ? "not " : "";
    const double infinity = std::numeric_limits<double>::infinity();
    if (p.exactly) {
        text += std::format("{} = {:.10g}", p.variable, p.range.from);
    } else {
        if (p.range.from != -infinity) {
            text += std::format("{:.10g} {} ", p.range.from, p.range.with_from ? "<=" : "<");
        }
        text += p.variable;
        if (p.range.to != infinity) {
            text += std::format(" {} {:.10g}", p.range.with_to ? "<=" : "<", p.range.to);
        }
    }
    std::string drags;
    if (p.from_draggable) drags = line.text.substr(p.from_start, p.from_end - p.from_start);
    if (p.to_draggable && !(p.exactly && p.from_draggable)) {
        drags +=
            (drags.empty() ? "" : " and ") + line.text.substr(p.to_start, p.to_end - p.to_start);
    }
    return drags.empty() ? text : text + ", drags " + drags;
}

std::shared_ptr<const sheet::TypedTable> table_with(const Texts& headings,
                                                    sheet::TypedSteps steps) {
    std::vector<sheet::TypedColumn> columns;
    for (const std::string& heading : headings) columns.push_back({.heading = heading});
    return std::make_shared<const sheet::TypedTable>(std::move(columns), std::move(steps));
}

}  // namespace

TEST_CASE("Random: a line says how X is distributed") {
    struct Example {
        std::string_view text;
        std::string_view said;
        std::string_view latex;
    };
    const Example examples[] = {
        {"X ~ N(100, 15)",
         "(mean 100, standard deviation 15) [15 Is the Variance: X ~ N(100, sqrt(15))]",
         "X \\sim N(100, 15)"},
        {"X~N(100,15^2)", "(mean 100, standard deviation 15)", "X \\sim N(100, 15^{2})"},
        {"X ~ N(-3, √2)", "(mean −3, standard deviation 1.414213562)", "X \\sim N(-3, \\sqrt{2})"},
        {"X ~ N(0, 1)", "(mean 0, standard deviation 1)", "X \\sim N(0, 1)"},
        {"X ~ B(10, 1/4)", "(mean 2.5, standard deviation 1.369306394)",
         "X \\sim B\\left( 10, \\frac{1}{4} \\right)"},
        {"X ~ Bin(10, 0.25)", "(mean 2.5, standard deviation 1.369306394)", "X \\sim B(10, 0.25)"},
        {"X ~ Geo(1/6)", "(mean 6, standard deviation 5.477225575)",
         "X \\sim \\operatorname{Geo}\\left( \\frac{1}{6} \\right)"},
        {"X ~ Po(4)", "(mean 4, standard deviation 2)", "X \\sim \\operatorname{Po}(4)"},
        {"T ~ t(9)", "(mean 0, standard deviation 1.133893419)", "T \\sim t(9)"},
        {"T ~ t(2)", "(mean 0, but no standard deviation)", "T \\sim t(2)"},
        {"T ~ t(1)", "(no mean, and no standard deviation)", "T \\sim t(1)"},
        {"X ~ chi2(3)", "(mean 3, standard deviation 2.449489743)", "X \\sim \\chi^{2}(3)"},
        {"X ~ F(3, 12)", "(mean 1.2, standard deviation 1.2489996)", "X \\sim F(3, 12)"},
        {"X ~ U(2, 6)", "(mean 4, standard deviation 1.154700538)", "X \\sim U(2, 6)"},
        {"X ~ Exp(1/5)", "(mean 5, standard deviation 5)",
         "X \\sim \\operatorname{Exp}\\left( \\frac{1}{5} \\right)"},
        {"x ~ N(0, 1)", "(mean 0, standard deviation 1)", "X \\sim N(0, 1)"},
        {"X1 ~ N(0, 1)", "(mean 0, standard deviation 1)", "X_{1} \\sim N(0, 1)"},
        {"height ~ N(0, 1)", "(mean 0, standard deviation 1)", "\\mathit{height} \\sim N(0, 1)"},
    };
    for (const Example& example : examples) {
        INFO(example.text);
        const Sheet sheet = sheet_of({std::string(example.text)});
        const Line& line = sheet.lines()[0];
        CHECK(line.kind == LineKind::Distribution);
        CHECK(said(line) == example.said);
        REQUIRE(line.formula);
        CHECK(latex(*line.formula) == example.latex);
    }

    // Names in small letters, and as others write them
    for (const std::string_view text : {"X~n(0,1)", "X~normal(0,1)", "X~NORM(0,1)"}) {
        CHECK(latex(*sheet_of({std::string(text)}).lines()[0].formula) == "X \\sim N(0, 1)");
    }
    for (const std::string_view text :
         {"X~geo(1/2)", "X~geom(1/2)", "X~poisson(3)", "X~t(5)", "X~T(5)", "X~unif(2,3)",
          "X~u(2,3)", "X~b(3,1/2)", "X~f(2,3)", "X~exp(2)", "X~EXPONENTIAL(2)", "X~χ²(3)"}) {
        INFO(text);
        CHECK(sheet_of({std::string(text)}).lines()[0].distribution);
    }

    // The numbers can be formulas, and use other lines.
    CHECK(last_said({"n = 10", "X ~ B(n, 1/n)"}) == "(mean 1, standard deviation 0.9486832981)");
    CHECK(last_said({"m = 100", "s = 15", "X ~ N(m, s)"}) == "(mean 100, standard deviation 15)");
    CHECK(last_said({"m = 100", "s = -15", "X ~ N(m, s^2)"}) ==
          "(mean 100, standard deviation 15)");
}

TEST_CASE("Random: probabilities and moments are numbers") {
    struct Example {
        std::string_view random;
        std::string_view text;
        std::string_view result;
    };
    const Example examples[] = {
        {"X ~ N(100, 15)", "P(85 < X < 115)", "0.6826894921"},
        {"X ~ N(100, 15)", "P(115 > X > 85)", "0.6826894921"},
        {"X ~ N(100, 15)", "P(85 <= X <= 115)", "0.6826894921"},
        {"X ~ N(100, 15)", "P(X > 130)", "0.02275013195"},
        {"X ~ N(100, 15)", "P(130 < X)", "0.02275013195"},
        {"X ~ N(100, 15)", "Pr(X > 130)", "0.02275013195"},
        {"X ~ N(100, 15)", "P(x > 130)", "0.02275013195"},
        {"X ~ N(100, 15)", "P(X < 120)", "0.9087887803"},
        {"X ~ N(100, 15)", "1 - P(X < 130)", "0.02275013195"},
        {"X ~ N(100, 15)", "P(X < 100)^10", "0.0009765625"},
        {"X ~ N(100, 15)", "P(X < 100)P(X < 130)", "0.488624934"},
        {"X ~ N(100, 15)", "P(X > 300)", "7.406412772e-41"},
        {"X ~ N(100, 15)", "E(X)", "100"},
        {"X ~ N(100, 15)", "Var(X)", "225"},
        {"X ~ N(100, 15)", "stdev(X)", "15"},
        {"X ~ B(10, 1/4)", "P(X = 3)", "0.2502822876"},
        {"X ~ B(10, 1/4)", "P(X <= 3)", "0.7758750916"},
        {"X ~ B(10, 1/4)", "P(X < 3)", "0.525592804"},
        {"X ~ B(10, 1/4)", "P(X >= 3)", "0.474407196"},
        {"X ~ B(10, 1/4)", "P(1 < X <= 3)", "0.5318498611"},
        {"X ~ B(10, 1/4)", "P(1 <= X < 3)", "0.4692792892"},
        {"X ~ B(10, 1/4)", "P(X = 2.5)", "0"},
        {"X ~ B(10, 1/4)", "1 - P(X = 0)", "0.9436864853"},
        {"X ~ B(10, 1/4)", "P(X > 3)/P(X > 1)", "0.2964714134"},
        {"X ~ B(10, 1/4)", "E(X)", "5/2 = 2.5"},
        {"X ~ B(3, 1/3)", "P(X = 1)", "4/9 ≈ 0.4444444444"},
        {"X ~ B(10, 1/2)", "P(X = 3)", "15/128 = 0.1171875"},
        {"X ~ B(10, 0.5)", "P(X = 3)", "0.1171875"},
        {"X ~ U(2, 6)", "P(X < 3)", "1/4 = 0.25"},
        {"T ~ t(9)", "P(T < 2)", "0.9617235881"},
        {"T ~ t(1)", "E(T)", "wrong: t(ν) has a mean only for ν > 1"},
        {"", "P(Z < 1.96)", "0.9750021049"},
        {"", "P(|Z| < 1.96)", "0.9500042097"},
        {"", "P(|Z| > 1.96)", "0.0499957903"},
    };
    for (const Example& example : examples) {
        INFO(example.random << "; " << example.text);
        CHECK(last_said({std::string(example.random), std::string(example.text)}) ==
              example.result);
    }
}

TEST_CASE("Random: what the graph shades for a line") {
    const std::string normal = "X ~ N(100, 15)";
    CHECK(shaded({normal, "P(85 < X < 115)"}) == "85 < X < 115, drags 85 and 115");
    CHECK(shaded({normal, "P(115 > X > 85)"}) == "85 < X < 115, drags 85 and 115");
    CHECK(shaded({normal, "P(X >= 130)"}) == "130 <= X, drags 130");
    CHECK(shaded({normal, "p = P(X < 120)"}) == "X < 120, drags 120");
    CHECK(shaded({normal, "1 - P(X < 100 - 15)"}) == "not X < 85, drags 100 - 15");
    CHECK(shaded({normal, "a = 90", "P(a < X < 110)"}) == "90 < X < 110, drags 110");
    CHECK(shaded({normal, "P(X < a) = 0.95"}) == "X < 124.6728044");
    CHECK(shaded({"X ~ B(10, 1/4)", "P(X = 3)"}) == "X = 3, drags 3");
    CHECK(shaded({"X ~ B(10, 1/4)", "1 - P(X = 0)"}) == "not X = 0, drags 0");
    CHECK(shaded({"X ~ B(10, 1/4)", "P(X <= k) = 0.9"}) == "X <= 4");
    CHECK(shaded({"P(|Z| < 1.96)"}) == "-1.96 < Z < 1.96, drags 1.96");
    CHECK(shaded({"P(|Z| > 1.96)"}) == "not -1.96 <= Z <= 1.96, drags 1.96");
    CHECK(shaded({"P(-a < Z < a) = 0.95"}) == "-1.959963985 < Z < 1.959963985");
    CHECK(shaded({"X ~ N(m, s)", "P(X < 5) = 0.1, P(X > 9) = 0.3"}) == "X < 5, drags 5");
    // More than one P( ) is none that could be shaded.
    CHECK(shaded({normal, "2P(X < 3)"}).empty());
    CHECK(shaded({normal, "P(X < 3) + P(X > 5)"}).empty());
    CHECK(shaded({normal, "E(X)"}).empty());
    CHECK(shaded({normal, "y = P(X < x)"}).empty());

    // The line of X, and none for a Z that no line defines.
    const Sheet sheet = sheet_of({"2", normal, "P(X < 3)", "P(Z < 3)"});
    CHECK(sheet.lines()[2].probability->line == 1);
    CHECK(sheet.lines()[2].probability->distribution ==
          stats::Distribution{DistributionKind::Normal, 100, 15});
    CHECK_FALSE(sheet.lines()[3].probability->line);
    CHECK(sheet.lines()[3].probability->distribution == stats::Distribution{});
}

TEST_CASE("Random: notes and buttons beside a line") {
    CHECK(last_said({"X ~ N(100, 15)", "P(X = 100)"}) ==
          "0 (X can be any number, so each single one has probability 0)");
    CHECK(last_said({"P(X < 3)"}) == "unfinished: X has no distribution yet [Add X ~ N(0, 1)]");
    CHECK(last_said({"P(x < 3)"}) == "unfinished: X has no distribution yet [Add X ~ N(0, 1)]");
    CHECK(last_said({"y = P(X < x)"}) == "unfinished: X has no distribution yet [Add X ~ N(0, 1)]");
    // No button that does not help: X is a number, or a function, already.
    for (const std::string line : {"X = 3", "X(t) = 3t", "X(t) ="}) {
        INFO(line);
        const Sheet sheet = sheet_of({line, "P(x < 3)"});
        CHECK(sheet.lines()[1].added.empty());
        CHECK(sheet.lines()[1].problem.message ==
              "One side has to be a random variable, as in P(X < 3)");
    }
    CHECK(last_said({"X ~ N(100, 225)"}) ==
          "(mean 100, standard deviation 225) [225 Is the Variance: X ~ N(100, sqrt(225))]");
    CHECK(last_said({"X ~ N(100, sqrt(225))"}) == "(mean 100, standard deviation 15)");
    // Points that are written like 10 nCr 3 in some textbooks
    CHECK(last_said({"C(10, 3)"}) ==
          "(C is the name of a point here) [Write nCr(10, 3): nCr(10, 3)]");
    CHECK(last_said({"P(10, 3)"}) ==
          "(P is the name of a point here) [Write nPr(10, 3): nPr(10, 3)]");
    CHECK(last_said({"C(2.5, 1)"}).empty());
    CHECK(last_said({"nCr ~ N(0, 1)", "C(10, 3)"}).empty());  // nCr means something else here
    CHECK(last_said({"A(10, 3)"}).empty());
    CHECK(last_said({"C = (10, 3)"}).empty());
}

TEST_CASE("Random: P(X < a) = 0.95 finds a") {
    struct Example {
        std::string_view random;
        std::string_view text;
        std::string_view result;
    };
    const Example examples[] = {
        {"X ~ N(100, 15)", "P(X < a) = 0.95", "a = 124.6728044"},
        {"X ~ N(100, 15)", "0.95 = P(X < a)", "a = 124.6728044"},
        {"X ~ N(100, 15)", "P(X < x) = 0.95", "x = 124.6728044"},
        {"X ~ N(100, 15)", "P(X < a) = P(X > 110)", "a = 90"},
        {"X ~ N(100, 15)", "P(X < a)/P(X < 100) = 0.3", "a = 84.45349916"},
        {"X ~ N(100, 15)", "P(a < X < a + 10) = 0.2", "a = 83.84075341; a = 106.1592466"},
        {"X ~ N(100, 15)", "P(a < X < a + 10) = 0.2, a > 100", "a = 106.1592466"},
        {"X ~ N(100, 15)", "P(100 < X < a) = 0.49999999", "a = 184.1800187"},
        {"X ~ N(100, 15)", "P(X < 120) = p", "p = 0.9087887803"},
        {"X ~ N(100, 15)", "P(X < a) = 0.05, P(X > b) = 0.05", "a = 75.3271956; b = 124.6728044"},
        {"", "P(-a < Z < a) = 0.95", "a = 1.959963985"},
        {"", "P(|Z| > a) = 0.05", "a = 1.959963985"},
        {"", "2P(Z > a) = 0.05", "a = 1.959963985"},
        {"", "P(Z < a) = 0.9999999999", "a = 6.361340902"},
        {"", "P(0 < Z < a) = 0.45", "a = 1.644853627"},
        // The letter in the distribution
        {"X ~ N(100, s)", "P(X < 120) = 0.9", "s = 15.60608292"},
        {"X ~ N(m, 15)", "P(X < 120) = 0.9", "m = 100.7767265"},
        {"X ~ N(a, 1)", "P(X < 3) = 0.2", "a = 3.841621234"},
        {"X ~ B(10, p)", "P(X <= 3) = 0.5", "p = 0.3550999679"},
        {"X ~ B(10, p)", "P(X = 3) = 0.2", "p = 0.1989498351; p = 0.4161547873"},
        {"X ~ Po(l)", "P(X = 0) = 0.3", "l = 1.203972804"},
        {"X ~ Po(l)", "P(X <= 2) = 0.4", "l = 3.105378597"},
        {"X ~ Geo(p)", "P(X <= 3) = 0.5", "p = 0.206299474"},
        {"X ~ Exp(r)", "P(X > 3) = 0.2", "r = 0.5364793041"},
        {"X ~ t(v)", "P(X < 2) = 0.96", "v = 8.117394951"},
        {"T ~ t(9)", "P(-c < T < c) = 0.95", "c = 2.262157163"},
        {"T ~ t(9)", "P(T < d) = 0.995", "d = 3.249835542"},
        // Two letters
        {"X ~ N(m, s)", "P(X < 5) = 0.1, P(X > 9) = 0.3", "m = 7.83850625; s = 2.214898196"},
        {"X ~ N(m, s^2)", "P(X < 5) = 0.1, P(X > 9) = 0.3", "m = 7.83850625; s = 2.214898196"},
        {"X ~ N(m, √v)", "P(X < 5) = 0.1, P(X > 9) = 0.3", "m = 7.83850625; v = 4.905774018"},
        {"X ~ U(a, b)", "P(X < 5) = 0.1, P(X > 9) = 0.3", "a = 4.333333333; b = 11"},
        // Whole numbers
        {"X ~ B(10, 1/4)", "P(X <= k) = 0.9", "P(X <= 3) = 0.7758750916; P(X <= 4) = 0.9218730927"},
        {"X ~ B(10, 1/4)", "P(X < k) = 0.9", "P(X < 4) = 0.7758750916; P(X < 5) = 0.9218730927"},
        {"X ~ Geo(1/6)", "P(X <= k) = 0.5", "P(X <= 3) = 0.4212962963; P(X <= 4) = 0.5177469136"},
        {"X ~ B(n, 0.05)", "P(X = 0) = 0.05",
         "n = 58: P(X = 0) = 0.05104686868; n = 59: P(X = 0) = 0.04849452525"},
        {"X ~ B(n, 0.5)", "P(X = 0) = 0.125", "n = 3"},
        // Nothing to find
        {"X ~ N(100, 15)", "P(X < 130) = 0.97724986805", "true, but for rounding"},
        {"X ~ N(100, 15)", "P(X < 100) = 1/2", "true"},
        {"", "P(Z < 1.96) = 0.975", "false: 0.9750021049 ≠ 0.975"},
        // The functions of a TI-84 in an equation
        {"", "normalcdf(-1E99, b, 100, 15) = 0.95", "b = 124.6728044"},
        {"", "normalpdf(z) = 0.1", "z = -1.663518296; z = 1.663518296"},
        {"", "tcdf(-1E99, q, 9) = 0.95", "q = 1.833112933"},
        {"", "n! = 120", "n = 5"},
        {"", "nCr(n, 2) = 45", "n = 10"},
    };
    for (const Example& example : examples) {
        INFO(example.random << "; " << example.text);
        CHECK(last_said({std::string(example.random), std::string(example.text)}) ==
              example.result);
    }
}

TEST_CASE("Random: other lines go on with what was found") {
    CHECK(last_said({"X ~ N(100, 15)", "P(X < a) = 0.95", "a"}) == "124.6728044");
    CHECK(last_said({"X ~ N(100, 15)", "a + 1", "P(X < a) = 0.95"}) == "a = 124.6728044");
    CHECK(said({"X ~ N(100, 15)", "a + 1", "P(X < a) = 0.95"})[1] == "125.6728044");
    CHECK(last_said({"X ~ N(100, s)", "P(X < 120) = 0.9", "stdev(X)"}) == "15.60608292");
    CHECK(last_said({"X ~ N(100, s)", "P(X < 120) = 0.9", "P(X < 100 + s)"}) == "0.8413447461");
    CHECK(said({"X ~ N(100, s)", "P(X < 120) = 0.9"})[0] ==
          "(mean 100, standard deviation 15.60608292)");
    // One line can need the letter of another one, in any order.
    CHECK(last_said({"X ~ N(100, 15)", "P(X < b) = 0.9", "P(X < a + b) = 0.95"}) ==
          "a = 5.449530921");
    CHECK(said({"X ~ N(100, 15)", "P(X < a + b) = 0.95", "P(X < b) = 0.9"})[1] ==
          "a = 5.449530921");
    CHECK(said({"X ~ N(m, s)", "Y ~ N(0, s)", "P(X < 5) = 0.1", "P(Y < 9) = 0.8"})[2] ==
          "m = 18.70445948");
    // A letter with more than one value, or that two lines look for
    CHECK(last_said({"X ~ B(10, 1/4)", "P(X <= k) = 0.9", "k + 1"}) ==
          "wrong: k can be 3 or 4, so k has no single value");
    CHECK(said({"X ~ B(10, p)", "P(X = 3) = 0.2"})[0] ==
          "wrong: p can be 0.1989498351 or 0.4161547873, so p has no single value");
    CHECK(last_said({"X ~ N(100, 15)", "P(X < a) = 0.9", "P(X < a) = 0.95", "a"}) ==
          "wrong: a has two values, because two lines look for it");
    // A line that says what a is comes first, wherever it is.
    CHECK(said({"X ~ N(100, 15)", "P(X < a) = 0.9", "a = 100"})[1] == "false: 0.5 ≠ 0.9");
}

TEST_CASE("Random: why nothing is found") {
    const std::string normal = "X ~ N(100, 15)";
    const auto why = [&normal](const std::string& text) { return last_said({normal, text}); };
    CHECK(why("P(X < a) = 1.2") == "wrong: A probability is a number from 0 to 1");
    CHECK(why("P(X < a) = -0.1") == "wrong: A probability is a number from 0 to 1");
    CHECK(why("P(X < a) = 1") == "wrong: There is no single a that gives this");
    CHECK(why("P(X > a) = 0") == "wrong: There is no single a that gives this");
    CHECK(why("P(X < a) = 0.95, a > 200") == "wrong: No a gives this");
    CHECK(why("P(a < X < a + 10) = 0.5") ==
          "wrong: No a gives this. The nearest is 0.2611173196, for a = 95");
    CHECK(why("P(120 < X < a) = 0.3") == "wrong: No a gives this. The nearest is 0.09121121973");
    CHECK(why("P(X < a) = 0.95, P(X > 9)") ==
          "unfinished: The second condition needs its =, as in P(X > 9) = 0.3");
    CHECK(why("P(X < a) = 0.95, P(X < 3) = 0.2") ==
          "wrong: There are more conditions here than letters without a value");

    const std::string both =
        "unfinished: m and s are not defined. To find both, add a second condition, as in P(X < 5) "
        "= 0.1, P(X > 9) = 0.3";
    CHECK(last_said({"X ~ N(m, s)", "P(X < 5) = 0.1"}) == both);
    CHECK(last_said({"X ~ N(m, s)", "P(X < 5) = 0.1, P(X > 9) = 0.95"}) ==
          "wrong: No m and s give this");
    const std::string together =
        " can only be found together as the numbers of X ~ N(m, s) or U(a, b)";
    CHECK(last_said({"X ~ N(m, 2s)", "P(X < 5) = 0.1, P(X > 9) = 0.3"}) ==
          "wrong: m and s" + together);
    CHECK(last_said({"X ~ B(n, p)", "P(X < 5) = 0.1, P(X > 9) = 0.3"}) ==
          "wrong: n and p" + together);
}

TEST_CASE("Random: lines that cannot be read, or are not finished") {
    struct Example {
        std::string_view text;
        std::string_view said;
    };
    const Example examples[] = {
        {"X ~", "unfinished: After ~ goes a distribution, as in X ~ N(100, 15)"},
        {"X ~ N", "unfinished: N needs two numbers, as in N(100, 15)"},
        {"X ~ N(100", "unfinished: N needs two numbers, as in N(100, 15)"},
        {"X ~ N(100,", "unfinished: N needs two numbers, as in N(100, 15)"},
        {"X ~ N()", "unfinished: N needs two numbers, as in N(100, 15)"},
        {"X ~ N(100)", "unfinished: N needs two numbers, as in N(100, 15)"},
        {"X ~ N(100,)", "unfinished: N needs two numbers, as in N(100, 15)"},
        {"X ~ Po(", "unfinished: Po needs one number, as in Po(4)"},
        {"X ~ N(1, 2, 3)", "wrong: N needs two numbers, as in N(100, 15)"},
        {"X ~ foo(3)", "wrong: After ~ goes a distribution, as in X ~ N(100, 15)"},
        {"y ~ m x + b", "wrong: ~ fits a formula to a table, and there is no table yet"},
        {"X, Y ~ N(0, 1)", "wrong: Each random variable needs a line of its own"},
        {"2X ~ N(0, 1)", "wrong: Before ~ goes a name, as in X ~ N(100, 15)"},
        {"X ~ N(0, 1) + 3",
         "wrong: A line with a distribution ends after it. The rest needs another line"},
        {"X ~ N(100, -2)", "wrong: The standard deviation has to be greater than 0"},
        {"X ~ N(100, 1 - 3)",
         "wrong: The standard deviation has to be greater than 0, but it is −2"},
        {"X ~ B(2.5, 0.25)", "wrong: The number of tries has to be a whole number from 1 to 10^9"},
        {"X ~ B(10, 1.25)", "wrong: The probability of a success has to be from 0 to 1"},
        {"X ~ N(Y, 1)", "unfinished: Y is not defined"},
        {"P(", "unfinished: Fill in the empty box"},
        {"P(X", "unfinished: P is not defined. A probability is written P(X < 3)"},
        {"P(X <", "unfinished: Fill in the empty box"},
        {"P(5 < 3)", "wrong: One side has to be a random variable, as in P(X < 3)"},
        {"P(90 < X > 110)", "wrong: Both signs have to point the same way, as in P(85 < X < 115)"},
        {"P(X > 3 | X > 1)", "wrong: P( ) with a | in it cannot be calculated yet"},
        {"nCr = 5", "wrong: nCr already has a meaning, so it cannot be defined"},
    };
    for (const Example& example : examples) {
        INFO(example.text);
        CHECK(last_said({std::string(example.text)}) == example.said);
    }
    CHECK(last_said({"X ~ N(0, 1)", "X ~ N(1, 1)"}) ==
          "wrong: X is already defined in another line");
    CHECK(last_said({"X ~ N(0, 1)", "X + 1"}) ==
          "wrong: X is a random variable: write P(X < 3), E(X) or stdev(X)");
    CHECK(last_said({"X ~ N(100, -2)", "P(X < 3)"}) ==
          "unfinished: There is a mistake in the line of X");
    CHECK(last_said({"X ~ N(100", "P(X < 3)"}) == "unfinished: The line of X is not finished");
    CHECK(said({"X ~ N(a, 1)", "a = P(X < 3)"})[0] ==
          "wrong: X and a need each other, so none has a value");
}

TEST_CASE("Random: names that already mean something stay what they are") {
    CHECK(said({"P(x) = x^2", "P(3)", "X ~ N(0, 1)", "P(X < 4)"})[1] == "9");
    CHECK(last_said({"P(x) = x^2", "X ~ N(0, 1)", "P(X < 4)"}) == "0.9999683288");
    CHECK(said({"E(x) = x + 1", "X ~ N(0, 1)", "E(X)", "E(3)"})[2] == "0");
    CHECK(last_said({"E(x) = x + 1", "X ~ N(0, 1)", "E(X)", "E(3)"}) == "4");
    CHECK(last_said({"N = 3", "X ~ N(0, 1)", "N + 1"}) == "4");
    CHECK(last_said({"B = 3", "10C3", "B"}) == "3");
    CHECK(last_said({"P(t) = 100e^(0.02t)", "P(0)"}) == "100");
    CHECK(last_said({"Z = 5", "Z + 1"}) == "6");
}

TEST_CASE("Random: curves of a random variable") {
    const Sheet normal = sheet_of({"X ~ N(100, 15)", "y = P(X < x)", "F(x) = P(X < x)", "F'(x)",
                                   "∫(F'(x), 85, 115)", "F(a) = 0.95"});
    // The line of X itself has its curve, and no special points on it but where others cross it.
    CHECK(normal.lines()[0].has_curve());
    CHECK_THAT(normal.value_at(0, 110), WithinRel(0.0212965337015, 1e-11));
    CHECK_THAT(normal.slope_at(0, 110), WithinRel(-0.0212965337015 * 10 / 225, 1e-11));
    const sheet::Search search{.from = -2000, .to = 2000, .count = 2001, .y_scale = 0.03};
    const std::vector<std::size_t> lines{0, 1};
    CHECK(normal.points(lines, {}, search).empty());
    const Sheet two = sheet_of({"X ~ N(100, 15)", "Y ~ N(130, 15)"});
    const std::vector<sheet::SpecialPoint> points = two.points(lines, lines, search);
    REQUIRE(points.size() == 1);
    CHECK(points[0].kind == sheet::PointKind::Intersection);
    CHECK_THAT(points[0].x, WithinRel(115, 1e-9));
    CHECK_THAT(normal.value_at(1, 101), WithinRel(0.5265764643, 1e-9));
    CHECK_THAT(normal.slope_at(1, 101), WithinRel(0.0265371150876, 1e-10));
    CHECK(normal.lines()[3].result_text == "normalpdf(x, 100, 15)");
    CHECK(normal.lines()[4].result_text == "0.6826894921");
    CHECK(normal.lines()[5].result_text == "a = 124.6728044");

    // One that only has whole numbers has bars instead, and its P(X <= x) steps.
    const Sheet binomial = sheet_of({"X ~ B(10, 1/4)", "f(x) = P(X <= x)", "f(3)", "f'(3)"});
    CHECK_FALSE(binomial.lines()[0].has_curve());
    CHECK_THAT(binomial.value_at(1, 3.7), WithinRel(0.775875091553, 1e-11));
    CHECK(binomial.lines()[2].result_text == "0.7758750916");
    CHECK(said(binomial.lines()[3]) ==
          "wrong: X is always a whole number here, so there is no derivative");
}

TEST_CASE("Random: curves that jump, and curves of dots") {
    using sheet::CurveShape;
    const auto shape = [](const std::string& text) {
        return sheet_of({"X ~ B(10, 1/4)", "Y ~ N(0, 1)", text}).lines()[2].shape;
    };
    for (const char* const text :
         {"y = x!", "y = (2x)!", "f(n) = n!", "y = 10 nCr x", "y = nPr(x, 2) + 1", "y = P(X = x)",
          "y = binompdf(10, 1/4, x)", "y = binompdf(x, 1/4, 3)", "y = binomcdf(x, 1/4, 3)",
          "y = P(X <= x) + x!"}) {
        INFO(text);
        CHECK(shape(text) == CurveShape::Dots);
    }
    for (const char* const text : {"y = P(X <= x)", "y = 1 - P(x < X < 5)",
                                   "y = binomcdf(10, 1/4, x)", "y = invBinom(x, 10, 1/4)"}) {
        INFO(text);
        CHECK(shape(text) == CurveShape::Steps);
        const Sheet sheet = sheet_of({"X ~ B(10, 1/4)", "Y ~ N(0, 1)", text});
        CHECK((sheet.derivative_text(2).empty() && sheet.integrand_text(2).empty()));
    }
    for (const char* const text :
         {"y = x^2", "y = 3!x", "y = 10 nCr 3x", "y = P(Y < x)", "y = P(X <= 3) x",
          "y = binompdf(10, x, 3)", "y = poissoncdf(x, 3)", "y = normalpdf(x)"}) {
        INFO(text);
        CHECK(shape(text) == CurveShape::Line);
    }

    const Sheet sheet = sheet_of({"y = 10 nCr x", "y = x"});
    const std::vector<sheet::Point> dots = sheet.curve(0, -3.5, 12.5, 100, 0.01);
    REQUIRE(dots.size() == 13);  // 0 to 12: there are none below 0
    CHECK((dots[0].x == 0 && dots[0].y == 1 && !std::signbit(dots[0].x)));
    CHECK((dots[3].x == 3 && dots[3].y == 120));
    CHECK((dots[12].x == 12 && dots[12].y == 0));
    CHECK(sheet.curve(0, -5000, 5000, 100, 0.01).size() == 51);  // each hundredth one
    CHECK(sheet.curve(0, 0.2, 0.8, 100, 0.01).empty());
    CHECK(sheet.curve(0, 1e300, 1.1e300, 100, 0.01).size() <= 100);
    const auto range = sheet.good_range(0, -10, 10);
    REQUIRE(range);
    CHECK((range->low == 1 && range->high == 252));
    const std::vector<std::size_t> lines{0, 1};
    CHECK(sheet.points(lines, lines, {.from = -10, .to = 10, .count = 1001, .y_scale = 0.01})
              .size() == 1);  // the zero of y = x
}

TEST_CASE("Random: what the buttons of a line add") {
    struct Example {
        std::string_view text;
        std::string_view probability;
        std::string_view table;
    };
    const Example examples[] = {
        {"X ~ N(100, 15)", "P(85 < X < 115)", "x | P(X<x) |  from 55 to 145 step 7.5"},
        {"X ~ B(10, 1/4)", "P(2 <= X <= 3)", "x | P(X=x) | P(X<=x) from 0 to 10 step 1"},
        {"n = 10; X ~ B(n, 1/n)", "P(0 <= X <= 2)", "x | P(X=x) | P(X<=x) from 0 to 10 step 1"},
        {"Y ~ Po(4)", "P(2 <= Y <= 6)", "x | P(Y=x) | P(Y<=x) from 0 to 11 step 1"},
        {"X ~ Geo(1/6)", "P(1 <= X <= 11)", "x | P(X=x) | P(X<=x) from 1 to 35 step 1"},
        {"T ~ t(9)", "P(-1.1 < T < 1.1)", "x | P(T<x) |  from -3.5 to 3.5 step 0.5"},
        {"X ~ chi2(3)", "P(0.6 < X < 5.4)", "x | P(X<x) |  from 0 to 11 step 1"},
        {"X ~ F(3, 12)", "P(0 < X < 2.4)", "x | P(X<x) |  from 0 to 5 step 0.5"},
        {"X ~ U(0, 1)", "P(0.21 < X < 0.79)", "x | P(X<x) |  from 0 to 1 step 0.1"},
        {"X ~ Exp(1)", "P(0 < X < 2)", "x | P(X<x) |  from 0 to 4 step 0.5"},
        {"X ~ B(1000, 1/2)", "P(485 <= X <= 515)", "x | P(X=x) | P(X<=x) from 455 to 545 step 1"},
        {"X ~ Po(100000)", "P(99684 <= X <= 100316)",
         "x | P(X=x) | P(X<=x) from 99950 to 100050 step 1"},
        {"X ~ B(5, 1)", "P(4 <= X <= 5)", "x | P(X=x) | P(X<=x) from 0 to 5 step 1"},
    };
    for (const Example& example : examples) {
        INFO(example.text);
        Texts texts;
        const std::size_t cut = example.text.find("; ");
        if (cut != std::string_view::npos) texts.emplace_back(example.text.substr(0, cut));
        texts.emplace_back(cut == std::string_view::npos ? example.text
                                                         : example.text.substr(cut + 2));
        const Sheet sheet = sheet_of(texts);
        const std::size_t i = texts.size() - 1;
        const std::string probability = sheet.probability_text(i);
        CHECK(probability == example.probability);
        const Sheet::TableHeadings headings = sheet.table_headings(i);
        REQUIRE(headings.steps);
        CHECK(std::format("{} | {} | {} from {} to {} step {}", headings.x, headings.curve,
                          headings.second, headings.steps->from, headings.steps->to,
                          headings.steps->step) == example.table);
        CHECK(sheet.derivative_text(i).empty());
        CHECK(sheet.integrand_text(i).empty());
        // Both work as they are.
        texts.push_back(probability);
        texts.emplace_back();
        Texts columns{headings.x, headings.curve};
        if (!headings.second.empty()) columns.push_back(headings.second);
        const Sheet after(texts, expr::AngleMode::Radians,
                          {{.line = i + 2, .typed = table_with(columns, *headings.steps)}});
        CHECK(after.lines()[i + 1].probability);
        const sheet::Table& table = after.tables()[0];
        for (std::size_t c = 0; c < columns.size(); ++c) {
            CHECK(table.columns()[c].heading == columns[c]);
            CHECK(table.columns()[c].problem.message.empty());
            CHECK_FALSE(table.columns()[c].plotted);
            for (const double value : table.values(c)) CHECK(std::isfinite(value));
        }
    }
    CHECK(sheet_of({"y = x^2"}).probability_text(0).empty());

    // The list of distributions, also where X is something already
    const auto added = [](const Texts& texts, DistributionKind kind) {
        const auto [random, probability] = sheet_of(texts).random_texts(kind);
        return random + "; " + probability;
    };
    CHECK(added({""}, DistributionKind::Normal) == "X ~ N(0, 1); P(-1 < X < 1)");
    CHECK(added({""}, DistributionKind::Binomial) == "X ~ B(10, 1/2); P(4 <= X <= 6)");
    CHECK(added({""}, DistributionKind::Student) == "T ~ t(9); P(-1.1 < T < 1.1)");
    CHECK(added({"P(X < 3)"}, DistributionKind::Normal) == "X ~ N(0, 1); P(-1 < X < 1)");
    CHECK(added({"X ~ N(0, 1)", "Y = 3"}, DistributionKind::Poisson) ==
          "W ~ Po(4); P(2 <= W <= 6)");
}

TEST_CASE("Random: columns with probabilities") {
    const Texts headings{"x", "P(X=x)", "P(X<=x)"};
    const auto of = [&headings](const Texts& texts) {
        return Sheet(texts, expr::AngleMode::Radians,
                     {{.line = 1, .typed = table_with(headings, {"0", "10", "1"})}});
    };
    const Sheet sheet = of({"X ~ B(10, 1/4)", ""});
    const sheet::Table& table = sheet.tables()[0];
    CHECK(latex(table.columns()[1].formula) == "P(X = x)");
    CHECK(latex(table.columns()[2].formula) == "P(X \\leq x)");
    CHECK(table.cell(1, 3).text == "0.2502823");
    CHECK(table.detail(2, 3).text == "P(X ≤ 3) ≈ 0.7758750916");
    // A small one stands with its decimal point below the others, and does not widen the column.
    CHECK(table.cell(1, 10).text == "9.537×10⁻⁷");
    CHECK(table.extent(1).before == 1);
    CHECK(table.extent(1).behind == 9);
    // They stay what they are when the line of X is gone.
    const Sheet without = of({"", ""});
    CHECK(without.tables()[0].columns()[1].heading == "P(X=x)");
    CHECK(without.tables()[0].columns()[1].problem.message == "X has no distribution yet");
    // Above numbers that were typed, P(X = x) is only a name.
    const Sheet typed(
        {""}, expr::AngleMode::Radians,
        {{.line = 0,
          .typed = std::make_shared<const sheet::TypedTable>(
              std::vector<sheet::TypedColumn>{{"x", {"0", "1"}}, {"P(X=x)", {"0.4", "0.6"}}})}});
    CHECK(typed.tables()[0].columns()[1].name == "P");
    CHECK(typed.tables()[0].columns()[1].note == "(X=x)");
}

TEST_CASE("Random: whatever is typed, each line has what its kind promises") {
    const std::vector<std::string> pieces{"X ~ N(0, 1)",
                                          "X ~ B(10, 1/4)",
                                          "X ~ ",
                                          "~",
                                          "X",
                                          "Y",
                                          "Z",
                                          "P(",
                                          "P(X < ",
                                          "P(X = ",
                                          "Pr(",
                                          ")",
                                          "(",
                                          "|",
                                          "|Z|",
                                          "<",
                                          "≤",
                                          ">",
                                          ">=",
                                          "=",
                                          " = 0.5",
                                          " = 0.95",
                                          ", ",
                                          "a",
                                          "k",
                                          "s",
                                          "x",
                                          "n",
                                          "0.5",
                                          "3",
                                          "10",
                                          "-",
                                          "+",
                                          "/",
                                          "^2",
                                          "!",
                                          "nCr",
                                          " nCr ",
                                          "nPr(",
                                          "C(10, 3)",
                                          "10C3",
                                          "E(",
                                          "Var(X)",
                                          "stdev(",
                                          "N(",
                                          "N(100, s)",
                                          "B(",
                                          "Geo(1/6)",
                                          "Po(4)",
                                          "t(9)",
                                          "chi2(3)",
                                          "F(3, 12)",
                                          "U(0, 1)",
                                          "Exp(",
                                          "normalcdf(",
                                          "invNorm(0.95)",
                                          "binompdf(10, 1/4, ",
                                          "tcdf(-2, 2, 9)",
                                          "f(x) = ",
                                          "a = ",
                                          "y = ",
                                          "'",
                                          " ",
                                          "∫(",
                                          "1E99"};
    std::mt19937_64 random(test_seed(20261229));
    const auto choose = [&random](std::size_t count) {
        return std::uniform_int_distribution<std::size_t>(0, count - 1)(random);
    };
    const auto is_start = [](std::string_view text, std::size_t at) {  // of a character
        return at == text.size() || (static_cast<unsigned char>(text[at]) & 0xC0U) != 0x80U;
    };
    for (int i = 0; i < 2500; ++i) {
        Texts texts(1 + choose(4));
        for (std::string& text : texts) {
            for (std::size_t k = choose(7); k > 0; --k) text += pieces[choose(pieces.size())];
        }
        if (choose(2) == 0) texts[0] = choose(2) == 0 ? "X ~ N(a, 2)" : "X ~ B(10, 1/4)";
        const Sheet sheet = sheet_of(texts);
        for (std::size_t k = 0; k < texts.size(); ++k) {
            const Line& line = sheet.lines()[k];
            std::string all;
            for (const std::string& text : texts) all += text + "\n";
            INFO("in\n" << all << "line: " << line.text << " says " << said(line));
            CHECK(line.distribution.has_value() == (line.kind == LineKind::Distribution));
            CHECK((!line.distribution || (line.note && line.formula)));
            CHECK((line.kind != LineKind::Wrong || !line.problem.message.empty()));
            CHECK((!line.value || std::isfinite(*line.value)));
            if (line.distribution) {
                const std::string text = sheet.probability_text(k);
                Texts more = texts;
                more.push_back(text);
                const Sheet after = sheet_of(more);
                INFO("its probability: " << text << " says " << said(after.lines().back()));
                CHECK(after.lines().back().value);
            }
            if (line.probability) {
                const sheet::LineProbability& p = *line.probability;
                CHECK((p.from_start <= p.from_end && p.from_end <= line.text.size()));
                CHECK((p.to_start <= p.to_end && p.to_end <= line.text.size()));
                CHECK((is_start(line.text, p.from_start) && is_start(line.text, p.from_end)));
                CHECK((is_start(line.text, p.to_start) && is_start(line.text, p.to_end)));
                CHECK_FALSE(std::isnan(p.range.from));
                CHECK_FALSE(std::isnan(p.range.to));
            }
            if (!line.added.empty()) {
                Texts more = texts;
                more.insert(more.begin(), line.added);
                const Line after = sheet_of(more).lines()[k + 1];
                INFO("then: " << said(after));
                CHECK(after.added != line.added);
            }
            if (line.note && !line.note->written.empty()) {
                Texts written = texts;
                written[k] = line.note->written;
                const Line after = sheet_of(written).lines()[k];
                INFO("written: " << after.text << " says " << said(after));
                CHECK((!after.note || after.note->written.empty()));
                CHECK(after.kind != LineKind::Wrong);
            }
        }
    }
}

TEST_CASE("Random: the C interface") {
    const char* const texts[] = {"X ~ B(10, 1/4)", "P(X <= 3)", "Y ~ N(100, 15)", "P(W < 3)"};
    CalcSheet* const sheet = calc_sheet_create(texts, 4, false, nullptr, 0, nullptr);
    const CalcLine binomial = calc_sheet_line(sheet, 0);
    CHECK(binomial.kind == CalcLineDistribution);
    REQUIRE(binomial.distribution != nullptr);
    CHECK(binomial.distribution->kind == CalcBinomial);
    CHECK(binomial.distribution->first == 10);
    CHECK(binomial.distribution->second == 0.25);
    CHECK(calc_distribution_is_discrete(*binomial.distribution));
    CHECK_FALSE(binomial.has_curve);
    CHECK_THAT(calc_distribution_density(*binomial.distribution, 3),
               WithinRel(0.250282287598, 1e-11));
    CHECK(calc_distribution_density(*binomial.distribution, 2.5) == 0);
    const CalcProbabilityRange range{-std::numeric_limits<double>::infinity(), 3, false, true};
    CHECK_THAT(calc_distribution_probability(*binomial.distribution, range, false),
               WithinRel(0.775875091553, 1e-11));
    CHECK_THAT(calc_distribution_probability(*binomial.distribution, range, true),
               WithinRel(1 - 0.775875091553, 1e-10));
    const CalcDistributionView view = calc_distribution_view(*binomial.distribution);
    CHECK((view.from <= 0 && view.to >= 8 && view.top > 0.28));
    CHECK(std::string(binomial.note.message) == "mean 2.5, standard deviation 1.369306394");
    CHECK(std::string(binomial.note.button).empty());

    const CalcLine shaded_line = calc_sheet_line(sheet, 1);
    REQUIRE(shaded_line.probability != nullptr);
    CHECK((shaded_line.probability->has_line && shaded_line.probability->line == 0));
    CHECK(std::string(shaded_line.probability->variable) == "X");
    CHECK((shaded_line.probability->to_start == 7 && shaded_line.probability->to_end == 8));
    CHECK(shaded_line.distribution == nullptr);

    const CalcLine normal = calc_sheet_line(sheet, 2);
    CHECK(normal.has_curve);
    CHECK(std::string(normal.note.button) == "15 Is the Variance");
    CHECK(std::string(normal.note.written) == "Y ~ N(100, sqrt(15))");
    CHECK(std::string(calc_sheet_line(sheet, 3).added) == "W ~ N(0, 1)");

    CHECK(std::string(calc_sheet_probability_text(sheet, 2)) == "P(85 < Y < 115)");
    const CalcTableHeadings headings = calc_sheet_table_headings(sheet, 0);
    CHECK(std::string(headings.second) == "P(X<=x)");
    CHECK(std::string(headings.to) == "10");
    const CalcRandomTexts added = calc_sheet_random_texts(sheet, CalcUniform);
    CHECK(std::string(added.variable) == "W ~ U(0, 1)");
    CHECK(std::string(added.probability) == "P(0.21 < W < 0.79)");
    calc_sheet_destroy(sheet);

    std::size_t count = 0;
    const CalcDistributionName* const names = calc_distribution_names(&count);
    REQUIRE(count == 9);
    CHECK(std::string(names[0].name) == "N");
    CHECK(std::string(names[0].shown) == "N(μ, σ)");
    CHECK(std::string(names[0].title) == "Normal");
    CHECK(names[0].start.kind == CalcNormal);
    CHECK((names[0].start.first == 0 && names[0].start.second == 1));
    for (std::size_t i = 0; i < count; ++i) {
        INFO(names[i].title);
        CHECK_FALSE(std::string(names[i].about).empty());
        REQUIRE(names[i].formula != nullptr);
        CHECK(names[i].formula->part_count == 4);  // X, ~, N and (μ, σ)
        CHECK(names[i].start.kind == names[i].kind);
    }
}
