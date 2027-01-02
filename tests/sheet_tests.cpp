// Tests for the sheet of the Mac app (step 18): how a line is read, what it gives, how a textbook
// would set it, and its curve. The rules are in docs/07-mac-app.md, section 3.

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <cmath>
#include <cstddef>
#include <format>
#include <functional>
#include <limits>
#include <numbers>
#include <numeric>
#include <optional>
#include <random>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "calc/expr/evaluator.hpp"
#include "calc/expr/limits.hpp"
#include "calc/expr/trig.hpp"
#include "calc/sheet/curve.hpp"
#include "calc/sheet/derivative.hpp"
#include "calc/sheet/exact.hpp"
#include "calc/sheet/expression.hpp"
#include "calc/sheet/formula.hpp"
#include "calc/sheet/points.hpp"
#include "calc/sheet/reader.hpp"
#include "calc/sheet/sheet.hpp"
#include "calc_sheet.h"
#include "seed.hpp"

using namespace calc;
using Catch::Matchers::WithinAbs;
using Catch::Matchers::WithinRel;
using sheet::Line;
using sheet::LineKind;
using sheet::Names;
using sheet::Point;
using sheet::Range;
using sheet::Sheet;

namespace {

using Texts = std::vector<std::string>;

Sheet sheet_of(const Texts& texts, expr::AngleMode angle_mode = expr::AngleMode::Radians) {
    return Sheet(texts, angle_mode);
}

// The last line of a sheet with these lines.
Line last_line(const Texts& texts) { return sheet_of(texts).lines().back(); }

// How the text is read, as in "((x ^ 3) - (a * x))", or why it cannot be read.
std::string read(std::string_view text, const Names& names = {}, std::string_view parameter = "x") {
    const sheet::Tokens tokens = sheet::tokenize(text);
    if (tokens.problem) return "problem: " + tokens.problem->message;
    const auto expression = sheet::read_expression(tokens.tokens, names, parameter);
    if (expression) return to_text(**expression);
    return (expression.error().unfinished ? "unfinished: " : "problem: ") +
           expression.error().message;
}

std::string kind_name(LineKind kind) {
    switch (kind) {
        case LineKind::Empty:
            return "empty";
        case LineKind::Unfinished:
            return "unfinished";
        case LineKind::Wrong:
            return "wrong";
        case LineKind::Number:
            return "number";
        case LineKind::Variable:
            return "variable";
        case LineKind::Function:
            return "function";
        case LineKind::Curve:
            return "curve";
        case LineKind::Equation:
            return "equation";
        case LineKind::Fit:
            return "fit";
        case LineKind::Points:
            return "points";
        case LineKind::Distribution:
            return "distribution";
        case LineKind::List:
            return "list";
        case LineKind::Matrix:
            return "matrix";
        case LineKind::Statistics:
            return "statistics";
        case LineKind::Histogram:
            return "histogram";
        case LineKind::BoxPlot:
            return "box plot";
    }
    return "?";
}

// What a line says is wrong. A formula in it has spaces that do not break; here they are plain.
std::string message(const Line& line) {
    std::string text = line.problem.message;
    for (std::size_t at = 0; (at = text.find("\u00A0", at)) != std::string::npos;) {
        text.replace(at, 2, " ");
    }
    return text;
}

// The kind of each line and its result or message, as in "number 5".
std::string describe(const Line& line) {
    std::string text = kind_name(line.kind);
    if (!line.result_text.empty()) text += " " + line.result_text;
    if (!line.problem.message.empty()) text += ": " + message(line);
    return text;
}

Texts describe(const Sheet& sheet) {
    Texts all;
    for (const Line& line : sheet.lines()) all.push_back(describe(line));
    return all;
}

// The line with what its problem says in the place of what is wrong.
std::string corrected(const Line& line) {
    std::string text = line.text;
    const sheet::Problem& problem = line.problem;
    return text.replace(problem.from, problem.to - problem.from, problem.instead);
}

// What holds for the problem of line `i` of a sheet, whatever is typed.
void check_problem(Texts texts, std::size_t i) {
    const auto is_start = [](std::string_view text, std::size_t at) {  // of a character
        return at == text.size() || (static_cast<unsigned char>(text[at]) & 0xC0U) != 0x80U;
    };
    for (int corrections = 0;; ++corrections) {
        const Sheet sheet = sheet_of(texts);
        const Line& line = sheet.lines()[i];
        const sheet::Problem& problem = line.problem;
        INFO("line: " << line.text << " is " << describe(line));
        REQUIRE(problem.from <= problem.to);
        REQUIRE(problem.to <= line.text.size());
        CHECK((is_start(line.text, problem.from) && is_start(line.text, problem.to)));
        CHECK((!line.value || problem.message.empty()));
        CHECK((!problem.message.empty() || (problem.to == 0 && problem.instead.empty())));
        CHECK((!problem.can_wait || line.kind == LineKind::Unfinished));
        if (line.has_curve() && !problem.message.empty()) {  // it has no value for any x
            for (const double x : {-7.3, -1.0, 0.0, 0.5, 1.0, 2.0, 100.0}) {
                CHECK(std::isnan(sheet.value_at(i, x)));
            }
        }
        if (problem.instead.empty()) return;
        // Each correction gets further, so that the line has no more to correct in the end.
        REQUIRE(corrections < 30);
        CHECK(problem.from < problem.to);
        texts[i] = corrected(line);
    }
}

// The pieces of a curve: the points without the gaps between them.
std::vector<std::vector<Point>> pieces_of(const std::vector<Point>& points) {
    std::vector<std::vector<Point>> pieces(1);
    for (const Point& point : points) {
        if (!std::isnan(point.y)) {
            pieces.back().push_back(point);
        } else if (!pieces.back().empty()) {
            pieces.emplace_back();
        }
    }
    if (pieces.back().empty()) pieces.pop_back();
    return pieces;
}

std::vector<std::vector<Point>> curve_of(const std::string& text, double from = -10,
                                         double to = 10) {
    const Sheet sheet = sheet_of({text});
    INFO("curve: " << text << " is " << describe(sheet.lines()[0]));
    REQUIRE(sheet.lines()[0].has_curve());
    return pieces_of(sheet.curve(0, from, to, 1001, 0.01));
}

Range good_range_of(const std::string& text, double from = -10, double to = 10) {
    const std::optional<Range> range = sheet_of({text}).good_range(0, from, to);
    REQUIRE(range.has_value());
    return *range;
}

// The points a curve has from -10 to 10, as the app asks for them: "zero 0", "max -1 2".
Texts points_of(const Texts& texts, std::vector<std::size_t> lines = {0},
                std::vector<std::size_t> others = {},
                expr::AngleMode angle_mode = expr::AngleMode::Radians, double from = -10,
                double to = 10) {
    const Sheet sheet = sheet_of(texts, angle_mode);
    const sheet::Search search{.from = from, .to = to, .count = 801, .y_scale = 20};
    Texts found;
    for (const sheet::SpecialPoint& point : sheet.points(lines, others, search)) {
        const char* const kinds[] = {"zero", "max", "min", "cross"};
        // 12 digits: what is left is rounding
        found.push_back(std::format("{} {:.12g} {:.12g}", kinds[static_cast<int>(point.kind)],
                                    point.x + 0.0, point.y + 0.0));
        if (point.kind == sheet::PointKind::Intersection) {
            found.back() += std::format(" ({} {})", point.line, point.other);
        }
    }
    return found;
}

}  // namespace

TEST_CASE("Sheet: expressions are read as people write them") {
    const Names names{.variables = {"a", "b", "r", "radius", "v0", "ab2", "width", "θ"},
                      .functions = {"f", "g"}};
    struct Example {
        std::string_view text;
        std::string_view meaning;
    };
    const Example examples[] = {
        // Precedence, and the multiplication sign that is left out
        {"1+2*3", "(1 + (2 * 3))"},
        {"1-2-3", "((1 - 2) - 3)"},
        {"2^3^2", "(2 ^ (3 ^ 2))"},
        {"-2^2", "(-(2 ^ 2))"},
        {"2^-1", "(2 ^ (-1))"},
        {"-a+b", "((-a) + b)"},
        {"a*-b", "(a * (-b))"},
        {"2--3", "(2 - (-3))"},
        {"+5", "5"},
        {"2**3", "(2 ^ 3)"},
        {"x^3 - a x", "((x ^ 3) - (a * x))"},
        {"1/2x", "((1 / 2) * x)"},
        {"2x^2", "(2 * (x ^ 2))"},
        {"(a+1)(b-1)", "((a + 1) * (b - 1))"},
        {"2(3)", "(2 * 3)"},
        {"(1+2)3", "((1 + 2) * 3)"},
        {"4/3 pi 6^3", "(((4 / 3) * pi) * (6 ^ 3))"},
        {"2pi3", "((2 * pi) * 3)"},
        // Names: the whole word first, then the known names in it
        {"radius", "radius"},
        {"v0^2", "(v0 ^ 2)"},
        {"ax", "(a * x)"},
        {"pir^2", "(pi * (r ^ 2))"},
        {"xsinx", "(x * sin(x))"},
        {"2width", "(2 * width)"},
        {"width x", "(width * x)"},
        {"ab2", "ab2"},
        {"PI", "pi"},
        {"Sin(1)", "sin(1)"},
        {"2θ", "(2 * θ)"},
        // One letter that nothing defines can stand next to x, a variable, pi or a function
        {"mx", "(m * x)"},
        {"mx^2", "(m * (x ^ 2))"},
        {"ksinx", "(k * sin(x))"},
        {"ksin(x)", "(k * sin(x))"},
        {"kf(2)", "(k * f(2))"},
        {"pih", "(pi * h)"},
        {"c0x", "(c0 * x)"},
        // An e with an exponent is the number e, also next to a letter: ae^x is a e^x
        {"ae^x", "(a * (e ^ x))"},
        {"ke^(2x)", "(k * (e ^ (2 * x)))"},
        {"2ae^x", "((2 * a) * (e ^ x))"},
        {"ke", "ke"},
        {"true^2", "(true ^ 2)"},
        // Nothing defines these. They stay one name, not c * t, cos(t) or a * r * e * a
        {"ct", "ct"},
        {"area", "area"},
        {"cost", "cost"},
        {"distance", "distance"},
        {"index", "index"},
        {"most(2)", "most(2)"},
        {"arcsinh(2)", "arcsinh(2)"},
        {"x2", "x2"},
        {"h(2)", "h(2)"},
        // Functions of the sheet, and the built-in ones with and without parentheses
        {"f(x+1)^2", "(f((x + 1)) ^ 2)"},
        {"2f(g(3))", "(2 * f(g(3)))"},
        {"af(2)", "(a * f(2))"},
        {"sin 2x", "sin((2 * x))"},
        {"sin x cos x", "(sin(x) * cos(x))"},
        {"sin x + 1", "(sin(x) + 1)"},
        {"sin -x", "sin((-x))"},
        {"sin x^2", "sin((x ^ 2))"},
        {"sin(x)^2", "(sin(x) ^ 2)"},
        {"sin^2 x", "(sin(x) ^ 2)"},
        {"sin^2(x)", "(sin(x) ^ 2)"},
        {"sin^-1 x", "asin(x)"},
        {"tan^(-1)(x)", "atan(x)"},
        {"ln^-1 x", "(ln(x) ^ (-1))"},
        {"ln 2 x", "ln((2 * x))"},
        {"root(x, 3)", "root(x, 3)"},
        // e after a number
        {"2e5", "2e5"},
        {"2e-3+1", "(2e-3 + 1)"},
        {"2e^x", "(2 * (e ^ x))"},
        {"2e", "(2 * e)"},
        {"2e-x", "((2 * e) - x)"},
        {"2E5", "2e5"},
        // Parentheses that are still open at the end are closed
        {"(1+2", "(1 + 2)"},
        {"sin(x", "sin(x)"},
        {"2(x+(1", "(2 * (x + 1))"},
        // Absolute values
        {"|x|", "abs(x)"},
        {"2|x-1|x", "((2 * abs((x - 1))) * x)"},
        {"|x|+|a|", "(abs(x) + abs(a))"},
        {"|x", "abs(x)"},
        // Signs from other keyboards and from input methods
        {"（1＋2）×3÷４", "(((1 + 2) * 3) / 4)"},
        {"1。5−１", "(1.5 - 1)"},
        {"root（8，3）", "root(8, 3)"},
        {"√2x", "sqrt((2 * x))"},
        {"√(x+1)", "sqrt((x + 1))"},
        {"√x²", "sqrt((x ^ 2))"},
        {"∛8", "cbrt(8)"},
        {"2π", "(2 * pi)"},
        {"x²+1", "((x ^ 2) + 1)"},
        {"10⁻³", "(10 ^ (-3))"},
        {"2ⁿ", "(2 ^ n)"},
        {"2·3", "(2 * 3)"},
        // Spaces do not matter, except between letters and between digits
        {"  1 +  2 ", "(1 + 2)"},
        {"a b", "(a * b)"},
        {"f (2)", "f(2)"},
        // Derivatives
        {"f'(2)", "f'(2)"},
        {"f''(x)", "f''(x)"},
        {"f′(x)", "f'(x)"},
        {"f\"(x)", "f''(x)"},
        {"2f'(x)^2", "(2 * (f'(x) ^ 2))"},
        {"h'(x)", "h'(x)"},  // h is not defined: the sheet says so
    };
    for (const Example& example : examples) {
        INFO("text: " << example.text);
        CHECK(read(example.text, names) == example.meaning);
    }
    // The parameter of a function hides a variable with the same name, and the other way round: a
    // function is still called in its own line.
    CHECK(read("4.9r^2 + a", names, "r") == "((4.9 * (r ^ 2)) + a)");
    CHECK(read("f f(2)", names, "f") == "(f * f(2))");
    CHECK(read("v1t - 4.9t^2", names, "t") == "((v1 * t) - (4.9 * (t ^ 2)))");
}

TEST_CASE("Sheet: what cannot be read, and what is only not finished") {
    const Names names{.variables = {"a"}, .functions = {"f"}};
    struct Example {
        std::string_view text;
        std::string_view problem;
    };
    const Example examples[] = {
        // Half of a line
        {"2+", "unfinished: Something is missing after +"},
        {"(1+", "unfinished: Something is missing after +"},
        {"2*", "unfinished: Something is missing after ·"},
        {"-", "unfinished: Something is missing after −"},
        {"sin", "unfinished: sin needs a value, as in sin(pi/6)"},
        {"sin^2", "unfinished: sin needs a value, as in sin(pi/6)"},
        {"root", "unfinished: root needs two values, as in root(8, 3)"},
        {"f", "unfinished: f needs a value, as in f(2)"},
        {"f'", "unfinished: f' needs a value, as in f'(2)"},
        {"(2+)", "unfinished: Something is missing after +"},
        {"1/(x-)", "unfinished: Something is missing after −"},
        {"f(2*)", "unfinished: Something is missing after ·"},
        {"2*/3", "unfinished: Something is missing after ·"},
        {"2 + *3", "unfinished: Something is missing before ·"},
        {"x^^2", "unfinished: Something is missing before the exponent"},
        {"(/3)", "unfinished: Fill in the empty box"},
        {"2 + .", "problem: A point needs a digit next to it"},
        // The app draws an empty box in these.
        {"(", "unfinished: Fill in the empty box"},
        {"sin(", "unfinished: Fill in the empty box"},
        {"f(", "unfinished: Fill in the empty box"},
        {"|", "unfinished: Fill in the empty box"},
        {"2^", "unfinished: Fill in the empty box"},
        {"root(8,", "unfinished: Fill in the empty box"},
        {"√", "unfinished: Fill in the empty box"},
        {"()", "unfinished: Fill in the empty box"},
        {"root(,3)", "unfinished: Fill in the empty box"},
        {"(1/)", "unfinished: Fill in the empty box"},
        {"(2^)", "unfinished: Fill in the empty box"},
        // Wrong
        {"(1+2))", "problem: There is no ( for this )"},
        {")", "problem: There is no ( for this )"},
        {"2 + )", "problem: There is no ( for this )"},
        {"2 3", "problem: Something is missing between 2 and 3"},
        {"x 2", "problem: Something is missing between x and 2"},
        {"x^2 4", "problem: Something is missing before 4"},
        {"1, 5", "problem: A list is written in [ ]"},
        {"1,2,3", "problem: A list is written in [ ]"},
        {"2 + 1, 5", "problem: A list is written in [ ]"},
        // Lines that are only points are read in another way (sheet_point_tests.cpp).
        {"(1, 5) + 2",
         "problem: A point has a line of its own, as in P = (2, 3). A vector is written in [ ]"},
        {"2(1, 5)",
         "problem: A point has a line of its own, as in P = (2, 3). A vector is written in [ ]"},
        {"1.2.3", "problem: 1.2.3 has too many points"},
        {"1e999", "problem: 1e999 is too large"},
        {"1e-999", "problem: 1e-999 is too small"},
        {"root(8)", "problem: root takes 2 values, as in root(8, 3)"},
        {"root(27, 3, 2)", "problem: root takes 2 values, as in root(8, 3)"},
        {"sqrt(1, 2)", "problem: sqrt takes 1 value, as in sqrt(2)"},
        {"f + 1", "problem: f is a function: write f(2)"},
        {"f(1, 2)", "problem: f takes one value, as in f(2)"},
        {"f'2", "problem: f' is a function: write f'(2)"},
        {"f''''''''''(2)", "problem: A function can have at most 9 ', as in f''(x)"},
        {"a'", "problem: A ' goes after a function or a ), as in f'(x) and (x^2)'"},
        {"x^2'", "problem: A ' goes after a function or a ), as in f'(x) and (x^2)'"},
        {"g' + 1", "problem: g' is a function: write g'(2)"},
        {"sin'(x)", "problem: For the derivative, write sin(x)'"},
        {"f(2)'", "problem: Write the ' before the (, as in f'(2)"},
        {"5 % 2", "problem: % cannot be used yet"},
        {"floor(2.5)", "problem: floor cannot be used yet"},
        {"sort([3, 1])", "problem: sort cannot be used yet"},
        {"corr([3, 1], [2, 5])", "problem: For r, fit a line to a table, as in y ~ m x + b"},
        {"length([3, 1])",
         "problem: Write count(L) for how many numbers a list has, or norm(u) for the length of a "
         "vector"},
        {"x^2 + 1, x > 0", "problem: Only an equation can have a range yet, as in x^2 = 2, x > 0"},
        {"∫(e^-x, 0, infinity)", "problem: infinity cannot be used yet"},
        {"log2", "problem: For a logarithm with base 2, write ln(8)/ln(2)"},
        {"sec(1/)", "problem: sec cannot be used yet. Write 1/cos(x)"},
        {"d/dx", "problem: A derivative is written with a ', as in (x^2)'"},
        {"2 ; 3", "problem: A list is written in [ ]"},
    };
    for (const Example& example : examples) {
        INFO("text: " << example.text);
        CHECK(read(example.text, names) == example.problem);
    }
    CHECK(read("0e-999", names) == "0e-999");  // 0 is not too small
}

TEST_CASE("Sheet: one expression gives the same value as in the terminal program") {
    // Expressions with every sign written out, which both programs read in the same way.
    std::mt19937_64 random(test_seed(20261217));
    const auto choose = [&random](int count) {
        return std::uniform_int_distribution<int>(0, count - 1)(random);
    };
    const auto make = [&](const auto& self, int depth) -> std::string {
        if (depth == 0 || choose(4) == 0) {
            return choose(2) == 0 ? std::to_string(choose(20))
                                  : std::format("{}.{}", choose(10), choose(100));
        }
        const std::string left = self(self, depth - 1);
        switch (choose(8)) {
            case 0:
                return "(" + left + ")";
            case 1:
                return "-" + left;
            case 2:
                return std::format("{}({})",
                                   std::vector{"sqrt", "sin", "cos", "ln", "exp",
                                               "abs"}[static_cast<std::size_t>(choose(6))],
                                   left);
            case 3:  // a decimal exponent, because the app reads x^(1/3) as a root
                return std::format(
                    "({})^{}", left,
                    std::vector{"2", "3", "0.5", "-1"}[static_cast<std::size_t>(choose(4))]);
            default:
                return left + std::vector{"+", "-", "*", "/"}[static_cast<std::size_t>(choose(4))] +
                       self(self, depth - 1);
        }
    };
    int values = 0;
    for (int i = 0; i < 3000; ++i) {
        const std::string text = make(make, 4);
        INFO("text: " << text);
        const auto expected = expr::evaluate_line(text, {});
        const Line line = last_line({text});
        // The app also calculates with the roots of negative numbers, and says so.
        if (!expected && (line.complex || line.note)) continue;
        REQUIRE(line.value.has_value() == expected.has_value());
        if (!expected) continue;
        CHECK(*line.value == expected->value);
        ++values;
    }
    CHECK(values > 1500);  // enough of them are not errors
}

TEST_CASE("Sheet: the kinds of lines") {
    struct Example {
        std::string_view text;
        std::string_view line;
    };
    const Example examples[] = {
        {"", "empty"},
        {"   ", "empty"},
        {"2 + 3", "number 5"},
        {"2+3=", "number 5"},
        {"1/3+1/6", "number 1/2 = 0.5"},
        {"1.5e20", "number 1.5e20"},
        {"a = 3", "variable"},
        {"a = -3", "variable"},
        {"a = 2*3", "variable 6"},
        {"radius = 3.7", "variable"},
        {"v_max = 2", "variable"},
        {"f(x) = x^2 - 2", "function"},
        {"s(t) = 4.9t^2", "function"},
        {"g(x) = 3", "function"},
        {"f（x）＝x²", "function"},
        {"y = x^2", "curve"},
        {"y(x) = x^2", "curve"},
        {"y = 2", "curve"},
        {"x^2 - 2", "curve"},
        // Half of a line
        {"a =", "unfinished: Something is missing after ="},
        {"f(x) =", "unfinished: Something is missing after ="},
        {"f(x) = x^", "unfinished: Fill in the empty box"},
        {"y =", "unfinished: Something is missing after ="},
        {"2+", "unfinished: Something is missing after +"},
        {"2+=", "unfinished: Something is missing after +"},
        // A name that has no value yet
        {"f(x)", "unfinished: f is not defined. Write f(x) = … on another line"},
        {"2a", "unfinished: a is not defined"},
        {"x2", "unfinished: x2 is not defined"},
        {"s(t) = x", "unfinished: x has no value here, because s is a function of t"},
        {"∫(t, 0, 1) + x = y + s", "wrong: An integral cannot be used in a curve yet"},
        {"2y", "unfinished: y can only be at the start of a line, as in y = x^2"},
        {"*2", "unfinished: There is no result above to go on from"},
        // Names that cannot be defined
        {"e = 5", "wrong: e already has a meaning, so it cannot be defined"},
        {"π = 3", "wrong: π already has a meaning, so it cannot be defined"},
        {"f(e) = 2e", "wrong: e already has a meaning. Use another letter, as in f(x)"},
        {"x(t) = t", "wrong: x is the horizontal axis. Use another name for the function"},
        {"a = x^2", "wrong: For a function, write a(x) = …"},
        // Equations (step 20; more of them below)
        {"x^2 = 2", "equation x = -√2 ≈ -1.414213562; x = √2 ≈ 1.414213562"},
        {"sin(x) = x", "equation x = 0"},
        {"x = 2", "equation"},
        {"= 2", "wrong: Something is missing before ="},
        {"x < 3",
         "wrong: Inequalities cannot be drawn yet. < and > give the range of an equation, "
         "as in x^2 = 2, x > 0"},
        // Later steps
        {"f(x,y) = x", "wrong: A function can only have one value yet, as in f(x) = x^2"},
        {"a = 3 = 3", "wrong: Between two equations goes a comma, as in x + y = 5, x − y = 1"},
        // Errors of the calculation
        {"1/0", "wrong: Division by zero"},
        {"a = 1/0", "wrong: Division by zero"},
        {"10^400", "wrong: This is too large. Numbers go up to about 1.8·10^308"},
        {"sqrt(-4)", "number 2i"},
        {"(-8)^0.5", "number 2.828427125i"},
        {"(-8)^(1/2)", "number 2√2 i ≈ 2.828427125i"},
    };
    for (const Example& example : examples) {
        INFO("line: " << example.text);
        CHECK(describe(last_line({std::string(example.text)})) == example.line);
    }
    CHECK(last_line({"a = 3"}).value == 3);
    CHECK(last_line({"a = -2.5"}).adjustable);
    CHECK_FALSE(last_line({"a = 2*3"}).adjustable);
    // A slider that goes in steps of pi/6 can also change these, but not what other lines change.
    for (const std::string text : {"a = 3", "a = -2.5", "a = pi/6", "a = 2sqrt(3)", "a = 30°"}) {
        INFO("line: " << text);
        CHECK(last_line({text}).constant);
    }
    for (const std::string text : {"a = 2b", "a = f(2)", "a = f'(2)", "a = Ans + 1",
                                   "a = ∫(x, 0, 1)", "2 + 3", "a = 1/0", "f(x) = 3", "y = 3", ""}) {
        INFO("line: " << text);
        CHECK_FALSE(last_line({"b = 5", "f(x) = x^2", "7", text}).constant);
    }
    CHECK(last_line({"a = 3"}).name == "a");
    CHECK(last_line({"f(x) = x"}).name == "f");
}

TEST_CASE("Sheet: lines use the names of other lines, in any order") {
    CHECK(describe(sheet_of({"f(2)", "area", "f(x) = x^3 - a x", "a = 3", "area = pi radius^2",
                             "radius = 2a"})) == Texts{"number 2", "number 36π ≈ 113.0973355",
                                                       "function", "variable",
                                                       "variable 36π ≈ 113.0973355", "variable 6"});
    // A function can use another one.
    CHECK(describe(sheet_of({"f(x) = x^2", "g(x) = f(x+1) - f(x)", "g(3)", "f(f(3))"})) ==
          Texts{"function", "function", "number 7", "number 81"});
    // What a function needs is calculated first, even if only a later line says it.
    CHECK(describe(sheet_of({"g(1)", "g(x) = b x", "b = c + 1", "c = 1"})) ==
          Texts{"number 2", "function", "variable 2", "variable"});
}

TEST_CASE("Sheet: names without a value") {
    const Line line = last_line({"b = 2", "m x + b + c"});
    CHECK(describe(line) == "unfinished: m and c are not defined");
    CHECK(line.missing == Texts{"m", "c"});
    CHECK(last_line({"y = ax^2 + bx + c"}).missing == Texts{"a", "b", "c"});
    CHECK(last_line({"a+b+a+c"}).problem.message == "a, b and c are not defined");
    // It does not help to define these as a number.
    CHECK(last_line({"g(2)"}).missing.empty());
    CHECK(last_line({"2theta"}).missing == Texts{"θ"});  // as it is seen, also in the message
    CHECK(last_line({"2theta"}).problem.message == "θ is not defined");
    CHECK(last_line({"theta1 + v0"}).problem.message == "θ1 and v0 are not defined");
    CHECK(last_line({"2y"}).missing.empty());
    CHECK(last_line({"x2"}).missing.empty());

    // A line that is not finished or that is wrong defines its name all the same.
    CHECK(describe(sheet_of({"a =", "2a", "f(x) = x#", "f(2)", "b = 1/0", "g(x) = b", "g(1)"})) ==
          Texts{"unfinished: Something is missing after =", "unfinished: a has no value yet",
                "wrong: # has no meaning here", "unfinished: There is a mistake in the line of f",
                "wrong: Division by zero", "unfinished: There is a mistake in the line of b",
                "unfinished: g has no value yet"});
}

TEST_CASE("Sheet: a name is defined once") {
    CHECK(describe(sheet_of({"a = 3", "a = 4", "a(x) = x", "a"})) ==
          Texts{"variable", "wrong: a is already defined in another line",
                "wrong: a is already defined in another line", "number 3"});
}

TEST_CASE("Sheet: names that need each other") {
    CHECK(describe(sheet_of({"a = a + 1", "2a"})) ==
          Texts{"wrong: a cannot be calculated from itself",
                "unfinished: There is a mistake in the line of a"});
    CHECK(describe(sheet_of({"a = b", "b = c", "c = a", "d = 1", "b + d"})) ==
          Texts{"wrong: a, b and c need each other, so none has a value",
                "wrong: a, b and c need each other, so none has a value",
                "wrong: a, b and c need each other, so none has a value", "variable",
                "unfinished: There is a mistake in the line of b"});
    // Only the lines of the circle are wrong, not the one that leads to it.
    CHECK(describe(sheet_of({"2a", "a = f(1)", "f(x) = a x"})) ==
          Texts{"unfinished: There is a mistake in the line of a",
                "wrong: a and f need each other, so none has a value",
                "wrong: a and f need each other, so none has a value"});
    CHECK(describe(sheet_of({"f(x) = f(x) + 1"})) ==
          Texts{"wrong: f cannot be calculated from itself"});
    CHECK(describe(sheet_of({"c", "c = Ans"})) ==
          Texts{"wrong: a line with Ans and c need each other, so none has a value",
                "wrong: a line with Ans and c need each other, so none has a value"});
}

TEST_CASE("Sheet: a line that starts with an operator goes on from the result above") {
    CHECK(describe(sheet_of({"2+3", "*2", "^2", "", "f(x) = x", "y = x", "/4", "+1", "-1", "2Ans",
                             "a = 3", "*2"})) ==
          Texts{"number 5", "number 10", "number 100", "empty", "function", "curve", "number 25",
                "number 26", "number -1", "number -2", "variable", "number 6"});
    CHECK(describe(sheet_of({"5", "1/0", "*2"})).back() ==
          "unfinished: There is a mistake in the line above");
    CHECK(describe(sheet_of({"5", "2 +", "*2"})).back() ==
          "unfinished: The line above has no value yet");
    // Each line has its own Ans, also in a function that is used somewhere else.
    CHECK(describe(sheet_of({"5", "f(x) = x + Ans", "7", "f(1)", "+Ans"})) ==
          Texts{"number 5", "function", "number 7", "number 6", "number 12"});
}

TEST_CASE("Sheet: a line can go on from the solution of an equation") {
    struct Example {
        std::vector<std::string> lines;
        std::string_view last;
    };
    const Example examples[] = {
        {{"2r + 3 = 11", "*2"}, "number 8"},
        {{"h(t) = 1 - t^2/4", "2t - 1 = 0", "h(Ans)"}, "number 15/16 = 0.9375"},
        {{"-4.9t^2 + 2t + 15 = 0, t > 0", "*2"}, "number 3.93115847"},
        {{"7", "x = 2", "*3"}, "number 6"},
        {{"5", "x = Ans + 1", "*2"}, "number 12"},
        // As exact as the solution is
        {{"3x = 1", "+1/6"}, "number 1/2 = 0.5"},
        {{"3x = 0.5", "*2"}, "number 0.3333333333"},
        {{"x^3 = 2", "*1"}, "number 1.25992105"},
        // Equations that find letters, or several unknowns
        {{"X ~ N(100, 15)", "P(X < q) = 0.95", "+1"}, "number 125.6728044"},
        {{"4p = 8, 3p = 6", "*2"}, "number 4"},
        {{"2z = 3 + 4i", "+1"}, "number 5/2 + 2i = 2.5 + 2i"},
        {{"7", "x^2 = 2x - 1", "*5"}, "number 5"},
        {{"x^3 = 8", "+1"}, "number 3"},  // the others are not real
        // A result further up is never taken instead.
        {{"7", "x^2 = 4", "*2"},
         "wrong: Ans can be −2 or 2. For only 2, add , x > 0 to the equation"},
        {{"x^2 = 4, -5 < x < 5", "*2"}, "wrong: Ans can be −2 or 2, so Ans has no single value"},
        {{"x^3 = x", "*2"}, "wrong: Ans can be −1, 0 or 1, so Ans has no single value"},
        {{"x^4 = 5x^2 - 4", "*2"},
         "wrong: The equation above has 4 solutions, so Ans has no single value"},
        {{"z^2 = -4", "*2"},
         "wrong: The equation above has 2 solutions, so Ans has no single value"},
        {{"sin(x) = 1/2", "*2"},
         "wrong: The equation above has more than one solution, so Ans has no single value"},
        {{"x + 1 = x + 1", "*2"}, "wrong: Every x is a solution above, so Ans has no single value"},
        {{"x + 1 = x", "*2"}, "wrong: The equation above has no solution"},
        {{"x^2 = -1", "*2"}, "wrong: The equation above has no real solution"},
        {{"2x + y = 5, x - y = 1", "*2"},
         "wrong: The line above gives x and y, so Ans has no single value"},
        {{"x + y = 2, 2x + 2y = 4", "*2"},
         "wrong: The equations above have more than one solution, so Ans has no single value"},
        {{"x + y = 2, x + y = 3", "*2"}, "wrong: The equations above have no solution"},
        {{"7", "2x + = 5", "*2"}, "unfinished: The line above has no value yet"},
        // Curves have no result, and neither has what is only true.
        {{"7", "2x + y = 5", "*2"}, "number 14"},
        {{"7", "2 + 2 = 4", "*2"}, "number 14"},
    };
    for (const Example& example : examples) {
        CAPTURE(example.lines);
        CHECK(describe(sheet_of(example.lines)).back() == example.last);
    }
}

TEST_CASE("Sheet: errors inside a function say where") {
    const Sheet sheet = sheet_of({"f(x) = 1/x", "g(x) = f(x-2)", "g(2)", "1/(1-1)"});
    CHECK(message(sheet.lines()[2]) == "f(0): Division by zero, because x is 0");
    CHECK(message(sheet.lines()[3]) == "Division by zero, because 1 − 1 is 0");
}

TEST_CASE("Sheet: functions inside functions") {
    const Texts texts{"f(x) = x^2",        // 0
                      "g(x) = 2x + 1",     // 1
                      "f(g(x))",           // 2
                      "f(g(2))",           // 3
                      "g(f(2))",           // 4: the other way round is another value
                      "g(g(g(1)))",        // 5
                      "h(x) = f(g(x))",    // 6
                      "h'(x)",             // 7: the chain rule
                      "h'(1)",             // 8
                      "f(g(x)) = 9",       // 9
                      "∫(f(g(x)), 0, 1)",  // 10
                      "f'(g(x))",          // 11
                      "f(g(1/2)) + f(3)"};
    const Sheet sheet = sheet_of(texts);
    CHECK(describe(sheet) == Texts{"function", "function", "curve", "number 25", "number 9",
                                   "number 15", "function", "curve f'(g(x)) g'(x)", "number 12",
                                   "equation x = -2; x = 1", "number 13/3 ≈ 4.333333333", "curve",
                                   "number 13"});
    CHECK(sheet.value_at(2, 0.5) == 4);
    CHECK(sheet.value_at(6, 0.5) == 4);
    CHECK(sheet.value_at(7, 0.5) == 8);
    CHECK(sheet.slope_at(6, 0.5) == 8);
    CHECK(sheet.value_at(11, 0.5) == 4);  // f' at g(x), without the factor g'(x)

    // With a slider in them, and with an inner function that is not finished or not there
    CHECK(describe(sheet_of({"g'(3)", "g(3)", "g(x) = f(x)^a", "f(x) = a x", "a = 2"})) ==
          Texts{"number 24", "number 36", "function", "function", "variable"});
    CHECK(describe(sheet_of({"f(x) = x^2", "f(k(x))", "g(x) = f(", "f(g(2))"})) ==
          Texts{"function", "unfinished: k is not defined. Write k(x) = … on another line",
                "unfinished: Fill in the empty box", "unfinished: g has no value yet"});
    CHECK(message(last_line({"f(x) = ln(x)", "g(x) = f(1 - x)", "g(3)"})) ==
          "f(−2): ln needs a number greater than 0, but x is −2");
}

TEST_CASE("Sheet: a power with a fraction is a root") {
    struct Example {
        std::string_view text;
        double value;
    };
    const Example examples[] = {
        {"(-8)^(1/3)", -2}, {"(-8)^(2/3)", 4},   {"(-8)^(-1/3)", -0.5}, {"(-8)^-(1/3)", -0.5},
        {"8^(2/3)", 4},     {"(-32)^(3/5)", -8}, {"(-8)^(2/6)", -2},    {"(-8)^(1/-3)", -0.5},
        {"4^(1/2)", 2},     {"1000^(1/3)", 10},  {"(-8)^(4/2)", 64},    {"0^(1/3)", 0},
        {"(-2)^(0/3)", 1},  {"2^(1.5/0.5)", 8},  {"27^(1/3)", 3},       {"(-1)^(1/999)", -1},
    };
    for (const Example& example : examples) {
        INFO("text: " << example.text);
        CHECK(last_line({std::string(example.text)}).value == example.value);
    }
    CHECK(last_line({"n = 3", "(-27)^(1/n)"}).value == -3);  // not only for numbers as typed
    CHECK(message(last_line({"0^(-1/3)"})) == "0 to a negative power is a division by zero");
    CHECK(last_line({"2^(1/0)"}).problem.message == "Division by zero");
}

TEST_CASE("Sheet: degrees") {
    const Texts texts{"sin 30", "f(x) = cos(x)", "f(90)", "sin^-1(1)"};
    CHECK(describe(sheet_of(texts, expr::AngleMode::Degrees)) ==
          Texts{"number 1/2 = 0.5", "function", "number 0", "number 90"});
    CHECK(describe(sheet_of(texts))[0] == "number -0.9880316241");
    CHECK(sheet_of(texts, expr::AngleMode::Degrees).value_at(1, 180) == -1);
}

TEST_CASE("Sheet: the same lines in radians and in degrees") {
    const struct {
        std::string text, radians, degrees;
    } lines[] = {
        // With ° an angle is the same in both.
        {"sin(30°)", "number 1/2 = 0.5", "number 1/2 = 0.5"},
        {"sin 30°", "number 1/2 = 0.5", "number 1/2 = 0.5"},
        {"cos(60°)^2 + sin(60°)^2", "number 1", "number 1"},
        {"tan(90°)", "wrong: tan has no value at 90°", "wrong: tan has no value at 90°"},
        {"2*30°", "number π/3 ≈ 1.047197551", "number 60"},
        {"cos(pi)", "number -1", "number 0.9984971499"},
        {"tan(45)", "number 1.619775191", "number 1"},
        // What an inverse function gives is an angle.
        {"asin(1/2)", "number π/6 ≈ 0.5235987756 = 30°", "number 30"},
        {"acos(cos(200°))", "number 8π/9 ≈ 2.792526803 = 160°", "number 160"},
        {"sin(asin(0.3))", "number 0.3", "number 0.3"},
        // In a function, in its slope and under an integral
        {"f(x) = sin(2x)", "function", "function"},
        {"f(45°)", "number 1", "number 1"},
        {"f'(0)", "number 2", "number π/90 ≈ 0.03490658504"},
        {"∫(sin(x), 0, 180°)", "number 2", "number 114.591559"},
        // Equations: x is an angle, or with x° a number of degrees
        {"sin(x) = 1/2, 0° ≤ x ≤ 360°", "equation x = π/6 ≈ 0.5235987756; x = 5π/6 ≈ 2.617993878",
         "equation x = 30; x = 150"},
        {"sin(x°) = 1/2, 0 ≤ x ≤ 360", "equation x = 30; x = 150", "equation x = 30; x = 150"},
        {"tan(x) = 1", "equation x = π/4 + kπ; k ∈ ℤ", "equation x = 45 + 180k; k ∈ ℤ"},
    };
    Texts texts;
    Texts radians;
    Texts degrees;
    for (const auto& line : lines) {
        texts.push_back(line.text);
        radians.push_back(line.radians);
        degrees.push_back(line.degrees);
    }
    CHECK(describe(sheet_of(texts, expr::AngleMode::Radians)) == radians);
    CHECK(describe(sheet_of(texts, expr::AngleMode::Degrees)) == degrees);
}

// The hint of the last line of a sheet with these lines: what it says, its buttons, and the line
// that the first one writes. "" if there is none.
std::string hint(const Texts& texts, expr::AngleMode angle_mode = expr::AngleMode::Radians) {
    const std::optional<sheet::LineHint> found = sheet_of(texts, angle_mode).lines().back().hint;
    if (!found) return "";
    std::string text = found->message;
    if (!found->write_button.empty()) {
        text += std::format(" [{}: {}]", found->write_button, found->written);
    }
    if (!found->other_button.empty()) {
        text += std::format(" [{}: {}]", found->other_button, found->other_written);
    }
    if (!found->use_button.empty()) text += std::format(" [{}]", found->use_button);
    return text;
}

TEST_CASE("List: u · v multiplies number by number, and a hint says so for vectors") {
    const std::string says = "Number by number. For vectors: ";
    const auto below = [](const std::string& line) {
        return hint({"u = [1, 2, 3]", "v = [4, 5, 6]", "p = [3, 4]", "L = [1, 2, 3, 4]",
                     "A = [2, 1; 1, -1]", "a = 2", line});
    };
    CHECK(below("u*v") == says + "[dot(u, v): dot(u, v)] [cross(u, v): cross(u, v)]");
    CHECK(below("u × v") == says + "[dot(u, v): dot(u, v)] [cross(u, v): cross(u, v)]");
    CHECK(below("p·p") == says + "[dot(p, p): dot(p, p)]");
    CHECK(below("b = 2u*v + 1") ==
          says + "[dot(2u, v): b = dot(2u, v) + 1] [cross(2u, v): b = cross(2u, v) + 1]");
    CHECK(below("(u + v)*(u - v)") ==
          says + "[Dot Product: dot(u + v, u - v)] [Cross Product: cross(u + v, u - v)]");
    // The angle between them
    CHECK(below("acos(u*v/(norm(u) norm(v)))") ==
          says +
              "[dot(u, v): acos(dot(u, v)/(norm(u) norm(v)))] "
              "[cross(u, v): acos(cross(u, v)/(norm(u) norm(v)))]");
    CHECK(below("[1, 2]*[3, 4]") == says + "[Dot Product: dot([1, 2], [3, 4])]");

    const std::string length = "Number by number. The length of a vector: ";
    CHECK(below("u/|u|") == length + "[norm(u): u/norm(u)]");
    CHECK(below("b = a|p|^2") == length + "[norm(p): b = a norm(p)^2]");
    CHECK(below("b = ||p||") == length + "[norm(p): b = |norm(p)|]");
    CHECK(below("abs(u - v)") == length + "[norm(u - v): norm(u - v)]");
    CHECK(below("b = |[1, 2] - [3, 4]|") == length + "[Length: b = norm([1, 2] - [3, 4])]");

    for (const std::string line :
         {"u v",        "a*u",       "u*a",        "L*L",        "sum(u*v)",
          "(u*v)[1]",   "dot(u, v)", "A*p",        "A*A",        "u + v",
          "u*p",        "a*a",       "stats(u*v)", "[u*v; u]",   "[|u|; u]",
          "b = |a|",    "b = |A|",   "b = |L|",    "sum(|u|)",   "norm(u)",
          "u*[4, 5, 6", "|u",        "1 + (u*v",   "y = (|u|)'", "c = |count(x, 2)/u|"}) {
        INFO(line);
        CHECK(below(line) == "");
    }
}

TEST_CASE("Angles: a number of degrees in sin, cos or tan, where angles are in radians") {
    CHECK(hint({"sin(30)"}) == "30 radians, not 30° [Write 30°: sin(30°)] [Use Degrees]");
    CHECK(hint({"sin 30"}) == "30 radians, not 30° [Write 30°: sin 30°] [Use Degrees]");
    CHECK(hint({"tan(-45)"}) == "−45 radians, not −45° [Write −45°: tan(-45°)] [Use Degrees]");
    CHECK(hint({"a = 35", "tan(a)"}) == "35 radians, not 35° [Write a°: tan(a°)] [Use Degrees]");
    CHECK(hint({"theta = 45", "5cos(theta)^2"}) ==
          "45 radians, not 45° [Write θ°: 5cos(theta°)^2] [Use Degrees]");
    CHECK(hint({"sin^2(45)"}) == "45 radians, not 45° [Write 45°: sin^2(45°)] [Use Degrees]");
    CHECK(hint({"30", "sin(Ans)"}) == "30 radians, not 30° [Write Ans°: sin(Ans°)] [Use Degrees]");

    // More than a number or a name needs parentheses.
    CHECK(hint({"cos(90 - 35)"}) == "55 radians, not 55° [Write °: cos((90 - 35)°)] [Use Degrees]");
    CHECK(hint({"a = 20", "sin 2a + 1"}) ==
          "40 radians, not 40° [Write °: sin ((2a)°) + 1] [Use Degrees]");
    CHECK(hint({"sin(1000/3)"}) ==
          "333.3333333 radians, not degrees [Write °: sin((1000/3)°)] [Use Degrees]");

    // Several angles
    CHECK(hint({"sin(30) + cos(60)"}) ==
          "30 and 60 radians, not degrees [Write 30° and 60°: sin(30°) + cos(60°)] [Use Degrees]");
    CHECK(hint({"sin(30)^2 + cos(30)^2"}) ==
          "30 radians, not 30° [Write 30°: sin(30°)^2 + cos(30°)^2] [Use Degrees]");
    CHECK(hint({"sin 10 + sin 20 + sin 30"}) ==
          "10, 20 and 30 radians, not degrees [Write °: sin 10° + sin 20° + sin 30°] "
          "[Use Degrees]");
    CHECK(hint({"sin 10 + sin 20 + sin 30 + sin 40"}) ==
          "The angles are in radians, not degrees "
          "[Write °: sin 10° + sin 20° + sin 30° + sin 40°] [Use Degrees]");
    CHECK(hint({"sin(5) + cos(60)"}) ==
          "60 radians, not 60° [Write 60°: sin(5) + cos(60°)] [Use Degrees]");
    CHECK(hint({"sin(2cos 60)"}) == "60 radians, not 60° [Write 60°: sin(2cos 60°)] [Use Degrees]");
    CHECK(hint({"sin(20 + cos 60)"}) ==
          "19.04758702 and 60 radians, not degrees "
          "[Write °: sin((20 + cos 60°)°)] [Use Degrees]");

    // In curves and equations
    CHECK(hint({"y = x tan(35)"}) ==
          "35 radians, not 35° [Write 35°: y = x tan(35°)] [Use Degrees]");
    CHECK(hint({"5 / sin(40) = x / sin(60)"}) ==
          "40 and 60 radians, not degrees "
          "[Write 40° and 60°: 5 / sin(40°) = x / sin(60°)] [Use Degrees]");

    // What may well be meant in radians
    for (const std::string text :
         {"sin(9)", "sin(400)", "sin(30°)", "sin(10pi)", "sin(20 + 2pi)", "asin(0.3)", "sin(-5)",
          "sin^-1(1/30)", "ln(30)", "y = sin(30x)", "y = sin(x - 45)", "sin(asin(0.3) + 20)",
          "f(30) = 2", "", "sin(", "sin()", "1/0 + sin(30)", "∫(sin(30t), t, 0, 1)"}) {
        INFO(text);
        CHECK(hint({text}) == "");
    }
    CHECK(hint({"a = 30°", "sin(20 + a)"}) == "");
    CHECK(hint({"w = 2pi", "sin(5w)"}) == "");
    CHECK(hint({"f(x) = pi x", "sin(f(10))"}) == "");
}

TEST_CASE("Angles: the ends of a range or an integral, where angles are in radians") {
    CHECK(hint({"sin(x) = 1/2, 0 ≤ x ≤ 360"}) ==
          "360 radians, not 360° [Write 360°: sin(x) = 1/2, 0 ≤ x ≤ 360°] [Use Degrees]");
    CHECK(hint({"sin(x) = 1/2, -180 < x < 180"}) ==
          "−180 and 180 radians, not degrees "
          "[Write −180° and 180°: sin(x) = 1/2, -180° < x < 180°] [Use Degrees]");
    CHECK(hint({"a = 90", "tan(2t) = 1, 10 ≤ t ≤ a"}) ==
          "10 and 90 radians, not degrees "
          "[Write 10° and a°: tan(2t) = 1, 10° ≤ t ≤ a°] [Use Degrees]");
    CHECK(hint({"sin(x) = 1/2, 0 ≤ x ≤ 10"}) == "");
    CHECK(hint({"sin(x) = 1/2, 0 ≤ x ≤ 100"}) == "");
    CHECK(hint({"sin(x) = 1/2, 0 ≤ x ≤ 45pi"}) == "");
    CHECK(hint({"sin(x) = 1/2, 0 ≤ x ≤ 360°"}) == "");
    CHECK(hint({"x^2 = 2, 0 ≤ x ≤ 360"}) == "");

    // In degrees this integral is another number, so that is no way to put it right.
    CHECK(hint({"∫(sin(x), 0, 90)"}) == "90 radians, not 90° [Write 90°: ∫(sin(x), 0, 90°)]");
    CHECK(hint({"∫(sin(x), 0, 10)"}) == "");
    CHECK(hint({"∫(x^2, 0, 90)"}) == "");
}

TEST_CASE("Angles: pi in sin, cos or tan, where angles are in degrees") {
    const auto degrees = [](const Texts& texts) { return hint(texts, expr::AngleMode::Degrees); };
    CHECK(degrees({"sin(pi/6)"}) == "π/6 degrees, not radians [Use Radians]");
    CHECK(degrees({"sin(-pi/6)"}) == "−π/6 degrees, not radians [Use Radians]");
    CHECK(degrees({"cos 2pi"}) == "2π degrees, not radians [Use Radians]");
    CHECK(degrees({"sin(pi/6) + cos(pi/3)"}) == "π/6 and π/3 degrees, not radians [Use Radians]");
    CHECK(degrees({"a = pi/4", "tan(a)"}) == "π/4 degrees, not radians [Use Radians]");
    CHECK(degrees({"y = sin(2pi x)"}) == "The angle is in degrees, not radians [Use Radians]");
    CHECK(degrees({"y = sin(pi x) + cos(pi x)"}) ==
          "The angles are in degrees, not radians [Use Radians]");
    CHECK(degrees({"sin(x) = 1/2, 0 ≤ x ≤ 2pi"}) == "2π degrees, not radians [Use Radians]");
    CHECK(degrees({"sin(x) = 1/2, -pi < x < pi"}) == "−π and π degrees, not radians [Use Radians]");
    CHECK(degrees({"∫(sin(x), 0, pi)"}) == "π degrees, not radians [Use Radians]");

    // What may well be meant in degrees; 180/pi makes degrees of radians.
    for (const std::string text :
         {"sin(30)", "sin(0.5)", "sin(30°)", "pi sin(30)", "sin(180/pi)", "sin(0.5*180/pi)",
          "y = sin(x)", "sin(x) = 1/2, 0 ≤ x ≤ 360", "2pi r = 3", "∫(x, 0, pi)", "asin(1/2)"}) {
        INFO(text);
        CHECK(degrees({text}) == "");
    }
}

TEST_CASE("Angles: with the ° that a hint writes, a line is what it is in degrees") {
    // Sums, products and quotients of sin, cos and tan of whole numbers of degrees.
    std::mt19937_64 random(test_seed(20261225));
    const auto choose = [&random](int low, int high) {
        return std::uniform_int_distribution<int>(low, high)(random);
    };
    const Texts functions{"sin", "cos", "tan", "sin^2", "cos ^ 3", "2sin", "4 cos"};
    const Texts signs{" + ", " - ", "*", " ", "/"};
    int written = 0;
    for (int i = 0; i < 2000; ++i) {
        std::string text;
        for (int k = choose(1, 4); k > 0; --k) {
            text += functions[static_cast<std::size_t>(choose(0, 6))];
            const int angle = choose(10, 360);
            switch (choose(0, 4)) {
                case 0:
                    text += std::format(" {}", angle);
                    break;
                case 1:
                    text += std::format("(-{})", angle);
                    break;
                case 2:
                    text += std::format("({} + 1)", angle - 1);
                    break;
                case 3:
                    text += std::format(" 2a{}", choose(1, 3));
                    break;
                default:
                    text += std::format("({})", angle);
            }
            if (k > 1) text += signs[static_cast<std::size_t>(choose(0, 4))];
        }
        const Texts names{"a1 = 15", "a2 = 45", "a3 = 77"};
        const auto calculated = [&names](const std::string& line, expr::AngleMode angle_mode) {
            Texts texts = names;
            texts.push_back(line);
            return sheet_of(texts, angle_mode).lines().back();
        };
        const Line radians = calculated(text, expr::AngleMode::Radians);
        const Line degrees = calculated(text, expr::AngleMode::Degrees);
        INFO(text);
        if (!radians.value) continue;
        REQUIRE(radians.hint);
        const Line with_degrees = calculated(radians.hint->written, expr::AngleMode::Radians);
        INFO(radians.hint->written);
        CHECK_FALSE(with_degrees.hint);
        CHECK(with_degrees.value.has_value() == degrees.value.has_value());
        if (degrees.value && with_degrees.value) {
            CHECK_THAT(*with_degrees.value,
                       WithinRel(*degrees.value, 1e-11) || WithinAbs(*degrees.value, 1e-11));
            ++written;
        }
    }
    CHECK(written > 500);
}

TEST_CASE("Angles: what asin, acos and atan give, in degrees too") {
    const struct {
        std::string text, result;
    } lines[] = {
        {"asin(1/2)", "π/6 ≈ 0.5235987756 = 30°"},
        {"asin(0.5)", "0.5235987756 = 30°"},
        {"acos(-1)", "π ≈ 3.141592654 = 180°"},
        {"asin(0.3)", "0.304692654 ≈ 17.45760312°"},
        {"sin^-1(-1/2)", "-π/6 ≈ -0.5235987756 = -30°"},
        {"asin(0)", "0"},
        // Still an angle
        {"2atan(1)", "π/2 ≈ 1.570796327 = 90°"},
        {"-atan(1)/3", "-π/12 ≈ -0.2617993878 = -15°"},
        {"pi - asin(1/2)", "5π/6 ≈ 2.617993878 = 150°"},
        {"acos(1/2) + asin(1/2)", "π/2 ≈ 1.570796327 = 90°"},
        {"acos(0) - 60°", "π/6 ≈ 0.5235987756 = 30°"},
        // Not an angle
        {"sin(asin(0.3))", "0.3"},
        {"asin(1) + 1", "2.570796327"},
        {"5asin(1)^2", "12.3370055"},
        {"pi/6", "0.5235987756"},
        {"30°", "π/6 ≈ 0.5235987756"},
    };
    for (const auto& line : lines) {
        INFO(line.text);
        CHECK(last_line({line.text}).result_text == line.result);
    }
    const Sheet sheet = sheet_of({"a = asin(1/2)", "b = 2a", "*3", "b r", "r = 3"});
    CHECK(describe(sheet) ==
          Texts{"variable π/6 ≈ 0.5235987756 = 30°", "variable π/3 ≈ 1.047197551 = 60°",
                "number π ≈ 3.141592654 = 180°", "number π ≈ 3.141592654", "variable"});
    CHECK(sheet.lines()[0].copies == Texts{"π/6", "0.5235987756", "30°"});
}

TEST_CASE("Angles: whether a sheet has any, and which curves are waves") {
    const auto uses_angles = [](const Texts& texts) { return sheet_of(texts).uses_angles(); };
    CHECK(uses_angles({"1 + 1", "sin(30)"}));
    CHECK(uses_angles({"y = 2 atan(x)"}));
    CHECK(uses_angles({"x^2 = cos(x)"}));
    CHECK(uses_angles({"x = 2, 0 ≤ x ≤ tan(1)"}));
    CHECK(uses_angles({"30°"}));
    CHECK(uses_angles({"sin("}));  // while it is typed
    CHECK_FALSE(uses_angles({"1 + 1", "y = x^2", "pi r^2", "single = 3", "ln(x) = 1", ""}));

    const auto is_wave = [](const Texts& texts) { return last_line(texts).wave; };
    CHECK(is_wave({"y = 2sin(x) + 1"}));
    CHECK(is_wave({"f(x) = x cos(2x)"}));
    CHECK(is_wave({"g(x) = sin(x)", "y = g(x)^2"}));
    CHECK(is_wave({"g(x) = sin(x)", "g'(x)"}));
    CHECK(is_wave({"g(x) = 2x", "y = tan(g(x))"}));
    CHECK(is_wave({"sin(x) = 1/2"}));
    CHECK(is_wave({"∫(sin(x), 0, 1)"}));
    CHECK_FALSE(is_wave({"y = x sin(30)"}));
    CHECK_FALSE(is_wave({"g(x) = sin(x)", "y = x g(30)"}));
    CHECK_FALSE(is_wave({"y = asin(x)"}));
    CHECK_FALSE(is_wave({"sin(30)"}));
    CHECK_FALSE(is_wave({"y = x^2"}));
}

TEST_CASE("Sheet: nothing takes forever, and nothing overflows the stack") {
    // Each function uses the one before it 10 times.
    Texts texts{"f1(x) = x"};
    for (int i = 2; i <= 30; ++i) {
        std::string sum = std::format("f{}(x) = f{}(x)", i, i - 1);
        for (int k = 1; k < 10; ++k) sum += std::format(" + f{}(x)", i - 1);
        texts.push_back(sum);
    }
    texts.push_back("f30(1)");
    const Sheet doubling = sheet_of(texts);
    CHECK(describe(doubling.lines()[2]) == "function");
    CHECK(std::ranges::count(describe(doubling), "wrong: This takes too long to calculate") == 1);
    CHECK(describe(doubling.lines().back()) == "unfinished: f30 has no value yet");

    // A long chain of functions.
    texts = {"f1(x) = x"};
    for (int i = 2; i <= 600; ++i) texts.push_back(std::format("f{}(x) = f{}(x) + 1", i, i - 1));
    texts.push_back("f100(0)");
    CHECK(describe(sheet_of(texts).lines().back()) == "number 99");
    texts.push_back("f600(0)");
    CHECK(describe(sheet_of(texts).lines().back()) == "unfinished: f600 has no value yet");

    // A long chain of variables, from the last line to the first.
    texts.clear();
    for (int i = 1; i < 1000; ++i) texts.push_back(std::format("a{} = a{} + 1", i, i + 1));
    texts.push_back("a1000 = 1");
    CHECK(describe(sheet_of(texts).lines().front()) == "variable 1000");
    texts.push_back("2");
    CHECK(describe(sheet_of(texts).lines().back()) == "wrong: There are too many lines");

    CHECK(describe(last_line({"1" + std::string(1000, '1')})) == "wrong: This line is too long");
    for (const char sign : {'(', '-', '+', '|'}) {
        INFO("sign: " << sign);
        CHECK(describe(last_line({"1-" + std::string(900, sign) + "1"})) ==
              "wrong: This line is too complicated");
    }
    std::string sum = "1";
    for (int i = 0; i < 256; ++i) sum += "+1";
    CHECK(describe(last_line({sum})) == "number 257");
    CHECK(describe(last_line({sum + "+1"})) == "wrong: This line is too complicated");
}

// A place in a list, or another number below `count`, by chance.
using Choose = std::function<std::size_t(std::size_t count)>;

// Checks random sheets of lines that `line` makes.
void check_random_sheets(const std::function<std::string(const Choose&)>& line_of, int sheets,
                         std::uint32_t seed) {
    std::mt19937_64 random(seed);
    const Choose choose = [&random](std::size_t count) {
        return std::uniform_int_distribution<std::size_t>(0, count - 1)(random);
    };
    for (int i = 0; i < sheets; ++i) {
        Texts texts(1 + choose(4));
        for (std::string& text : texts) text = line_of(choose);
        const Sheet sheet = sheet_of(texts);
        REQUIRE(sheet.lines().size() == texts.size());
        for (std::size_t k = 0; k < texts.size(); ++k) {
            const Line& line = sheet.lines()[k];
            INFO("line: " << line.text << " is " << describe(line));
            const bool number = line.kind == LineKind::Number || line.kind == LineKind::Variable;
            CHECK((line.value || line.complex) == number);
            CHECK((!line.value || std::isfinite(*line.value)));
            CHECK((!line.complex ||
                   (!line.value && !line.complex->is_real() && std::isfinite(line.complex->re) &&
                    std::isfinite(line.complex->im))));
            CHECK((!line.polar || line.complex));
            CHECK((line.kind != LineKind::Wrong || !line.problem.message.empty()));
            CHECK((!(number || line.has_curve()) || line.formula));
            check_problem(texts, k);
            CHECK((!line.adjustable || line.kind == LineKind::Variable));
            if (const std::string added = sheet.derivative_text(k); !added.empty()) {
                Texts more = texts;
                more.insert(more.begin() + static_cast<std::ptrdiff_t>(k) + 1, added);
                const Sheet after = sheet_of(more);
                const Line& derived = after.lines()[k + 1];
                INFO("its derivative: " << added << " is " << describe(derived));
                CHECK(describe(after.lines()[k]) == describe(line));
                // A number of a list cannot be 2i, and not every function in a list has a
                // derivative.
                const std::string& message = derived.problem.message;
                CHECK((derived.has_curve() || derived.kind == LineKind::Number ||
                       message.ends_with("takes too long to calculate") ||
                       message == "This derivative cannot be calculated yet" ||
                       message.starts_with("This has to be a real number")));
            }
            if (line.hint) {
                CHECK((line.problem.message.empty() && !line.hint->message.empty()));
                const bool vectors = line.hint->message.starts_with("Number by number");
                for (const std::string& text : {line.hint->written, line.hint->other_written}) {
                    if (text.empty()) continue;
                    Texts written = texts;
                    written[k] = text;
                    const Line after = sheet_of(written).lines()[k];
                    INFO("written: " << after.text << " is " << describe(after));
                    const bool same = after.kind == line.kind;
                    if (vectors) {  // another list, a number, or a matrix with it
                        CHECK((same || after.value || after.kind == LineKind::Matrix ||
                               after.problem.message.starts_with("This is too large")));
                    } else {
                        CHECK_FALSE(after.hint);
                        CHECK((same || after.kind == LineKind::Wrong));
                    }
                }
            }
            if (line.kind == LineKind::Equation) {
                CHECK((line.formula && line.problem.message.empty()));
                std::string rows;
                const bool many =
                    !line.rows.empty() && line.rows[0].text == "Infinitely many solutions";
                for (std::size_t r = 0; r < line.rows.size(); ++r) {
                    const bool joined = r + line.joined > line.rows.size();
                    if (r > 0) rows += many && r == 1 ? ": " : joined ? ", " : "; ";
                    rows += line.rows[r].text;
                }
                CHECK(rows == line.result_text);
                CHECK((line.joined == 0 || (line.joined > 1 && line.joined <= line.rows.size())));
                CHECK(std::ranges::is_sorted(line.solutions, {}, &sheet::Solution::value));
                for (const sheet::Solution& solution : line.solutions) {
                    CHECK(std::isfinite(solution.value));
                    CHECK((std::isfinite(solution.period) && solution.period >= 0));
                }
            } else if (line.kind == LineKind::Points) {
                CHECK((line.formula && line.problem.message.empty() && !line.points.empty()));
                CHECK((line.rows.empty() || line.rows.size() == line.points.size()));
                CHECK(std::ranges::all_of(line.points, [](const Point& point) {
                    return std::isfinite(point.x) && std::isfinite(point.y);
                }));
            } else if (line.kind == LineKind::List) {
                CHECK((line.formula && line.problem.message.empty()));
                REQUIRE(line.list);
                CHECK_FALSE(line.list->numbers.empty());
                CHECK(std::ranges::all_of(line.list->numbers,
                                          [](double value) { return std::isfinite(value); }));
            } else if (line.kind == LineKind::Matrix) {
                CHECK((line.formula && line.problem.message.empty()));
                CHECK((line.rows.empty() && line.solutions.empty()));
                CHECK(line.copies.empty() == line.result_text.empty());
                // A copy is a matrix again, with the same numbers. It can be too long for a line.
                for (const std::string& copy : line.copies) {
                    if (copy.size() + 2 > calc::expr::kMaxInputLength) continue;
                    const Line again = sheet_of({"1 " + copy}).lines().front();
                    INFO("its copy " << copy << " is " << describe(again));
                    REQUIRE(again.kind == LineKind::Matrix);
                    CHECK(std::ranges::count(copy, ',') ==
                          std::ranges::count(again.copies.back(), ','));
                }
            } else {
                CHECK((line.rows.empty() && line.solutions.empty()));
            }
            CHECK((line.list != nullptr) == (line.kind == LineKind::List));
            CHECK(line.statistics.has_value() == (line.kind == LineKind::Statistics));
            CHECK(line.histogram.has_value() == (line.kind == LineKind::Histogram));
            CHECK(line.box_plot.has_value() == (line.kind == LineKind::BoxPlot));
            // A line such as (1, 2), ( has the points before what is wrong.
            CHECK((line.kind != LineKind::Points || !line.points.empty()));
            CHECK((line.kind == LineKind::Points || line.points.empty() ||
                   !line.problem.message.empty() ||
                   (line.kind == LineKind::Variable && line.complex) ||
                   (line.kind == LineKind::Equation && line.unknown == "z")));
            if (!line.complex_button.empty()) {
                // The other solutions are below the ones that are there already.
                const Sheet all(texts, expr::AngleMode::Radians, {}, {}, {k});
                const Line& more = all.lines()[k];
                CHECK(line.complex_button != "Show Only Real Solutions");
                CHECK(more.complex_button == "Show Only Real Solutions");
                CHECK(more.rows.size() > line.rows.size());
            }
            if (line.has_curve()) {
                const std::vector<Point> points = sheet.curve(k, -10, 10, 50, 0.1);
                if (line.shape == sheet::CurveShape::Dots) {  // of x!, from 0! to 10!
                    CHECK(std::ranges::all_of(
                        points, [](const Point& point) { return std::trunc(point.x) == point.x; }));
                } else {
                    CHECK(points.size() >= 50);
                }
                const auto range = sheet.good_range(k, -10, 10);
                CHECK((!range || range->low <= range->high));
            }
        }
    }
}

TEST_CASE("Sheet: whatever is typed, each line has what its kind promises") {
    const std::vector<std::string> pieces{"a",        "b",      "x",
                                          "f",        "y",      "(",
                                          ")",        "=",      "+",
                                          "-",        "*",      "/",
                                          "^",        ",",      "|",
                                          " ",        "1",      "2",
                                          ".",        "e",      "pi",
                                          "√",        "²",      "'",
                                          "\"",       "sin",    "!",
                                          "（",       "f(",     "x)",
                                          "Ans",      "_0",     "ln",
                                          "θ",        "0",      "∛",
                                          "root",     "\n",     "\xff",
                                          "\xe5",     "a = ",   "f(x) = ",
                                          "f(2)",     "y = ",   "角",
                                          "<",        "≤",      ">=",
                                          "tan",      "cos",    ", 0 ≤ x ≤ 9",
                                          "∫(",       "int(",   "dx",
                                          " dt",      "t",      "30",
                                          "°",        "sin 45", "y'",
                                          ")'",       "y''(",   "%",
                                          "[",        "]",      ":",
                                          "==",       "0/",     "1,000",
                                          "sec",      "log2(",  "d/dx ",
                                          "∞",        "(1, ",   "P(",
                                          "P = ",     "), (",   ", 2)",
                                          "[1, 2]",   "{",      "}",
                                          "...",      "[1, ",   "...4]",
                                          "L = ",     "L",      "L[2]",
                                          "[x, ",     "sum(",   "max(",
                                          "mean(L)",  "stats(", "histogram(",
                                          "boxplot(", "A = ",   "A",
                                          ";",        "; ",     "[2, 1; 1, -1]",
                                          "^T",       "^-1",    "det(",
                                          "A^T",      "][",     "[["};
    const auto line = [&pieces](const Choose& choose) {
        std::string text;
        for (std::size_t k = choose(12); k > 0; --k) text += pieces[choose(pieces.size())];
        return text;
    };
    check_random_sheets(line, 4000, test_seed(20261218));
}

TEST_CASE("Sheet: whatever is typed with complex numbers, each line has what its kind promises") {
    const Texts starts{
        "", "", "", "", "w = ", "z = ", "a = ", "f(z) = ", "f(x) = ", "y = ", "i = "};
    const Texts operands{"i",     "2i",   "(3 + 4i)", "(1 - i)", "z",  "z",       "x",
                         "w",     "a",    "3",        "0.5",     "0",  "1/3",     "pi",
                         "Ans",   "30°",  "1e300",    "√-4",     "√2", "e^(i x)", "x^2",
                         "f(2i)", "f(x)", "f'(1)",    "[1, 2]"};
    const Texts signs{" + ", " - ", "*", "/", " ", " + i ", " = ", ", "};
    const Texts functions{"arg(",  "conj(", "re(",  "im(", "abs(", "sqrt(",  "ln(",   "sin(",
                          "atan(", "f(",    "sum(", "e^(", "2^(",  "P(Z < ", "asin(", "("};
    const Texts ends{"^2", "^3", "^-1", "^i", "^(1/2)", "^(1/3)", "^0.5", "!", "'"};
    const Texts rests{"",        "",  "", " = 0", " = 0", " = i", " = 5", " = 0, z > 0",
                      ", 0, 1)", ")", "+"};
    const auto line = [&](const Choose& choose) {
        const auto one_of = [&choose](const Texts& all) { return all[choose(all.size())]; };
        const auto make = [&](const auto& self, int depth) -> std::string {
            if (depth == 0) return one_of(operands);
            switch (choose(6)) {
                case 0:
                    return one_of(functions) + self(self, depth - 1) + ")";
                case 1:
                    return "(" + self(self, depth - 1) + ")" + one_of(ends);
                case 2:
                    return "|" + self(self, depth - 1) + "|";
                case 3:
                    return self(self, depth - 1) + one_of(ends);
                default:
                    return self(self, depth - 1) + one_of(signs) + self(self, depth - 1);
            }
        };
        const std::string start = one_of(starts);
        return start + make(make, static_cast<int>(choose(4))) + one_of(rests);
    };
    check_random_sheets(line, 1000, test_seed(20261230));
}

TEST_CASE("List: whatever is typed, each line has what its kind promises") {
    const Texts starts{"", "", "", "", "L = ", "M = ", "a = ", "f(x) = ", "y = ", "X ~ "};
    const Texts operands{"L",         "L",         "M",          "[3, 5, 8]",
                         "[1...9]",   "[x, 2, a]", "[x, x^2]",   "[1/3, √2]",
                         "[]",        "[7]",       "x",          "x",
                         "a",         "2",         "0",          "1.5",
                         "L[2]",      "L[1, 3]",   "M[a]",       "f(x)",
                         "f(L)",      "Ans",       "i",          "1, 2, 3, 4, 5, 6",
                         "x, 2, x^2", "L, M",      "L, [1...3]", "3, 1, 4, 1, 5, 9, 2, 6, 5, 3"};
    const Texts signs{" + ", " - ", "*", "/", " ", "^", " = ", ", "};
    const Texts functions{"sum(",      "prod(", "count(", "mean(",      "median(",  "mode(",
                          "min(",      "max(",  "Q1(",    "Q3(",        "stdev(",   "stdevp(",
                          "var(",      "varp(", "norm(",  "dot(",       "cross(",   "sin(",
                          "sqrt(",     "(",     "|",      "P(X < ",     "nCr(",     "normalpdf(",
                          "E(",        "N(",    "B(",     "histogram(", "boxplot(", "stats(",
                          "binompdf(", "SD(",   "IQR(",   "range(",     "cis(",     "length("};
    const Texts ends{"^2", "^-1", "[1]", "[2, 1]", "!", "'", "''", "'(2)"};
    const Texts rests{"", "", "", "", "", "'", " = 5", ")", ", 2)", "]"};
    const auto line = [&](const Choose& choose) {
        const auto one_of = [&choose](const Texts& all) { return all[choose(all.size())]; };
        const auto make = [&](const auto& self, int depth) -> std::string {
            if (depth == 0) return one_of(operands);
            switch (choose(6)) {
                case 0:
                case 1: {
                    const std::string function = one_of(functions);
                    return function + self(self, depth - 1) + (function == "|" ? "|" : ")");
                }
                case 2:
                    return "(" + self(self, depth - 1) + ")" + one_of(ends);
                case 3:
                    return self(self, depth - 1) + one_of(ends);
                default:
                    return self(self, depth - 1) + one_of(signs) + self(self, depth - 1);
            }
        };
        const std::string start = one_of(starts);
        return start + make(make, static_cast<int>(choose(4))) + one_of(rests);
    };
    check_random_sheets(line, 2000, test_seed(20270108));
}

TEST_CASE("Sheet: whatever is typed with x and y, each line has what its kind promises") {
    const Texts starts{"", "", "", "", "y = ", "x = ", "a = ", "f(x) = ", "y(t) = "};
    const Texts operands{"x",  "y",    "y",    "x y", "2y",   "y(x + 1)", "(x - 1)y", "y/3",
                         "5",  "0",    "1/3",  "a",   "b",    "x^2",      "y^2",      "1/x",
                         "xy", "f(x)", "f(y)", "y'",  "y(2)", "sin(x)",   "√y",       "t"};
    const Texts signs{" + ", " - ", "*", "/", " = ", " = ", " = ", " "};
    const Texts rests{"", "", "", "", " = 5", " = 0", "'", ", 0 ≤ x ≤ 3", ",", "="};
    const auto line = [&](const Choose& choose) {
        const auto one_of = [&choose](const Texts& all) { return all[choose(all.size())]; };
        std::string text = one_of(starts) + one_of(operands);
        for (std::size_t k = choose(4); k > 0; --k) {
            const std::string more = one_of(operands);
            text += one_of(signs) + (choose(6) == 0 ? "(" + more + " + y)" : more);
        }
        return text + one_of(rests);
    };
    check_random_sheets(line, 1500, test_seed(20261231));
}

TEST_CASE("System: whatever is typed, each line has what its kind promises") {
    const Texts operands{"x",  "x",   "y",   "y",    "z",    "2x",   "3y",  "x/2",      "-y",
                         "5",  "1/3", "0",   "a",    "b",    "k",    "u v", "x y",      "x^2",
                         "√2", "1.5", "a x", "f(x)", "f(2)", "x(y)", "2^k", "L",        "sin(x)",
                         "x2", "xy",  "i",   "1e30", "Ans",  "1/a",  "y'",  "(x + y)/3"};
    const Texts signs{" + ", " + ", " - ", " - ", "*", " "};
    const Texts rests{"", "", "", "", "", "", ",", ", x", ", x > 0", " =", ", = 3", ",, x = 2"};
    const Texts others{"a = 2", "k = 0", "f(t) = 2t + 1", "L = [1, 2]", "y = x^2", "x + y = 3"};
    const auto line = [&](const Choose& choose) {
        const auto one_of = [&choose](const Texts& all) { return all[choose(all.size())]; };
        if (choose(4) == 0) return one_of(others);
        const auto side = [&] {
            std::string text = one_of(operands);
            for (std::size_t k = choose(3); k > 0; --k) text += one_of(signs) + one_of(operands);
            return text;
        };
        std::string text = side() + " = " + side();
        for (std::size_t k = choose(4); k > 0; --k) text += ", " + side() + " = " + side();
        return text + one_of(rests);
    };
    check_random_sheets(line, 1500, test_seed(20270101));
}

TEST_CASE("Matrix: whatever is typed, each line has what its kind promises") {
    const Texts starts{"", "", "", "", "A = ", "B = ", "u = ", "k = ", "T = ", "f(x) = ", "y = "};
    const Texts operands{"A",
                         "A",
                         "B",
                         "C",
                         "u",
                         "k",
                         "2",
                         "0",
                         "1/3",
                         "√2",
                         "[2, 1; 1, -1]",
                         "[1, 2, 3; 4, 5, 6]",
                         "[1/3, 0.5; 2, 0]",
                         "[[5, 1]]",
                         "[5; 1]",
                         "[5, 1]",
                         "[1, 2, 3]",
                         "[u; 1, 2]",
                         "[[1, 2][3, 4]]",
                         "identity(2)",
                         "A[1, 2]",
                         "A[1]",
                         "B[k]",
                         "x",
                         "i",
                         "Ans",
                         "1e200",
                         "[k, 1; 1, k]",
                         "[1, 2; 2, 4]",
                         "[1, 2; 3]",
                         "[, ; ,]",
                         "T"};
    const Texts signs{" + ", " - ", "*", "/", " ", " ", " ", " = ", ", ", "; ", ""};
    const Texts functions{"det(",  "rref(", "transpose(", "dot(", "cross(", "norm(", "sum(",
                          "mean(", "sqrt(", "|",          "(",    "-(",     "inv(",  "max("};
    const Texts ends{"^T", "^-1", "^2", "^-2", "^0", "^k", "[1]", "[1, 1]", "[2][1]", "!", "'"};
    const Texts bare{"det ", "rref ", "norm ", "transpose "};
    const Texts rests{"", "", "", "", "", " = A", " = B^T", ", u)", ")", "+", ";", "]"};
    const auto line = [&](const Choose& choose) {
        const auto one_of = [&choose](const Texts& all) { return all[choose(all.size())]; };
        const auto make = [&](const auto& self, int depth) -> std::string {
            if (depth == 0) return one_of(operands);
            switch (choose(7)) {
                case 0: {
                    const std::string function = one_of(functions);
                    return function + self(self, depth - 1) + (function == "|" ? "|" : ")");
                }
                case 1:
                    return "(" + self(self, depth - 1) + ")" + one_of(ends);
                case 2:
                    return self(self, depth - 1) + one_of(ends);
                case 3:
                    return one_of(bare) + self(self, depth - 1);
                default:
                    return self(self, depth - 1) + one_of(signs) + self(self, depth - 1);
            }
        };
        const std::string start = one_of(starts);
        return start + make(make, static_cast<int>(choose(4))) + one_of(rests);
    };
    check_random_sheets(line, 1500, test_seed(20270107));
}

TEST_CASE("Formula: lines are set as in a textbook") {
    struct Example {
        std::string_view text;
        std::string_view latex;
    };
    const Example examples[] = {
        {"f(x) = x^3 - a x", "f(x) = x^{3} - ax"},
        {"y = 1/2x", "y = \\frac{1}{2}x"},
        {"(x+1)/(x-1)", "\\frac{x + 1}{x - 1}"},
        {"x^(1/3)", "x^{1/3}"},
        {"x^(1/(x+1))", "x^{1/(x + 1)}"},
        {"x^(a+1)", "x^{a + 1}"},
        {"(2x)^2", "(2x)^{2}"},
        {"-2^2", "-2^{2}"},
        {"(-2)^2", "(-2)^{2}"},
        {"2*3", "2 \\cdot 3"},
        {"x*2", "x \\cdot 2"},
        {"a*-2", "a \\cdot (-2)"},
        {"a(a+1)", "a(a + 1)"},
        {"1-(2-3)", "1 - (2 - 3)"},
        {"1-(2+3)", "1 - (2 + 3)"},
        {"1+(2+3)", "1 + 2 + 3"},
        {"-(a+1)", "-(a + 1)"},
        {"a-(-a)", "a - (-a)"},
        {"xsinx", "x\\,\\sin(x)"},
        {"sin^2 x", "\\sin^{2}(x)"},
        {"sin(x)^a", "\\sin(x)^{a}"},
        {"asin(x)", "\\sin^{-1}(x)"},
        {"sqrt(x+1)", "\\sqrt{x + 1}"},
        {"sqrt(x)^3", "(\\sqrt{x})^{3}"},
        {"cbrt(x)", "\\sqrt[3]{x}"},
        {"root(x, 4)", "\\sqrt[4]{x}"},
        {"|x-1|", "|x - 1|"},
        {"exp(-x)", "e^{-x}"},
        {"2pi", "2\\pi"},
        {"1.5e-3x", "1.5 \\times 10^{-3}\\,x"},
        {"v0 = 2", "v_{0} = 2"},
        {"v_max = 2", "v_{\\mathit{max}} = 2"},
        {"theta = 2", "\\theta = 2"},
        {"radius = 3.70", "\\mathit{radius} = 3.70"},
        {"length width", "\\mathit{length} \\cdot \\mathit{width}"},
        {"2radius", "2\\,\\mathit{radius}"},
        {"g(2, 3)", "g(2, 3)"},
        {"*2", "\\operatorname{Ans} \\cdot 2"},
    };
    for (const Example& example : examples) {
        INFO("text: " << example.text);
        const Line line = sheet_of({std::string(example.text), "a = 3"}).lines()[0];
        REQUIRE(line.formula.has_value());
        CHECK(latex(*line.formula) == example.latex);
    }
    CHECK(latex(sheet::number_formula(-1.5e20)) == "-1.5 \\times 10^{20}");
    CHECK(latex(sheet::number_formula(2.25)) == "2.25");
}

TEST_CASE("Derivative: formulas as a textbook writes them") {
    struct Example {
        Texts definitions;  // the derivative of the function on the last line is shown
        std::string_view latex;
    };
    const Example examples[] = {
        {{"a = 3", "f(x) = x^3 - a x"}, "3x^{2} - a"},
        {{"f(x) = 5"}, "0"},
        {{"f(x) = 2x + 1"}, "2"},
        {{"f(x) = x^2 + 1 - 2x^2"}, "-2x"},
        {{"a = 3", "f(x) = sin(a x)"}, "a\\,\\cos(ax)"},
        {{"f(x) = x^2 sin(x)"}, "2x\\,\\sin(x) + x^{2}\\,\\cos(x)"},
        {{"f(x) = 1/x"}, "-\\frac{1}{x^{2}}"},
        {{"f(x) = 6/x^2"}, "-\\frac{12}{x^{3}}"},  // and not -12x/x^4
        {{"f(x) = 5/(2x^2)"}, "-\\frac{5}{x^{3}}"},
        {{"a = 2", "n = 3", "f(x) = a/x^n"}, "-\\frac{an}{x^{n + 1}}"},
        {{"f(x) = 1/(3 - 2x)^4"}, "\\frac{8}{(3 - 2x)^{5}}"},
        {{"f(x) = sqrt(x)"}, "\\frac{1}{2\\,\\sqrt{x}}"},
        {{"f(x) = sqrt(x^2+1)"}, "\\frac{x}{\\sqrt{x^{2} + 1}}"},
        {{"f(x) = (x+1)/(x-1)"}, "-\\frac{2}{(x - 1)^{2}}"},
        {{"f(x) = x/(x^2+1)"}, "\\frac{1 - x^{2}}{(x^{2} + 1)^{2}}"},
        {{"f(x) = x^(1/3)"}, "\\frac{1}{3}x^{-2/3}"},
        {{"s(t) = 4.9t^2"}, "9.8x"},
        {{"f(x) = 2.5x^2 + 0.5x"}, "5x + 0.5"},
        {{"f(x) = x^2/3.3"}, "\\frac{2x}{3.3}"},
        // 1/8.3 has no end as a decimal, but times 8.3 it is 1.
        {{"f(x) = ln(x/8.3)/2.9"}, "\\frac{1}{2.9x}"},
        {{"f(x) = (x/88.6)^2"}, "\\frac{0.02257336343x}{88.6}"},
        {{"f(x) = e^x"}, "e^{x}"},
        {{"f(x) = 2^x"}, "2^{x}\\,\\ln(2)"},
        {{"f(x) = exp(-x^2)"}, "-2x\\,e^{-x^{2}}"},
        {{"f(x) = x^x"}, "x^{x}(\\ln(x) + 1)"},
        {{"f(x) = ln(x)"}, "\\frac{1}{x}"},
        {{"f(x) = log(x)"}, "\\frac{1}{x\\,\\ln(10)}"},
        {{"f(x) = |x|"}, "\\frac{x}{|x|}"},
        {{"f(x) = tan(x)"}, "\\frac{1}{\\cos^{2}(x)}"},
        {{"f(x) = asin(x)"}, "\\frac{1}{\\sqrt{1 - x^{2}}}"},
        {{"f(x) = atan(x)"}, "\\frac{1}{x^{2} + 1}"},
        {{"f(x) = x sin(x) cos(x)"}, "\\cos(x)(\\sin(x) + x\\,\\cos(x)) - x\\,\\sin^{2}(x)"},
        // A function of a function keeps its name: the chain rule
        {{"f(x) = x^3", "g(x) = f(2x)"}, "2f'(2x)"},
        {{"f(x) = x^3", "g(x) = f(x^2)"}, "2xf'(x^{2})"},
    };
    for (const Example& example : examples) {
        Texts texts = example.definitions;
        const std::string name = texts.back().substr(0, 1);
        texts.push_back(name + "'(x)");
        INFO("function: " << example.definitions.back());
        const Line line = sheet_of(texts).lines().back();
        INFO("derivative: " << describe(line));
        REQUIRE(line.result.has_value());
        CHECK(latex(*line.result) == example.latex);
        CHECK(line.has_curve());
    }
}

TEST_CASE("Derivative: the value is the slope of the curve") {
    const std::string_view functions[] = {
        "x^3 - 3x",    "sin(3x)",     "x^2 sin(x)", "(x+1)/(x-1)", "x/(x^2+1)", "sqrt(x^2+1)",
        "x^(1/3)",     "e^x",         "2^x",        "exp(-x^2)",   "x^x",       "ln(x)",
        "log(x)",      "|x - 1|",     "tan(x)",     "asin(x/4)",   "acos(x/4)", "atan(x)",
        "cbrt(x)",     "root(x, 4)",  "x^(2/3)",    "x^-2",        "sin(x)^2",  "1/(1+e^-x)",
        "sin(cos(x))", "x ln(x) - x", "sqrt(x)/x",  "x^2.5",       "ln(|x|)",   "(2x)^3",
    };
    for (const auto angle_mode : {expr::AngleMode::Radians, expr::AngleMode::Degrees}) {
        for (const std::string_view function : functions) {
            const Sheet sheet = sheet_of({"f(x) = " + std::string(function), "f'(x)"}, angle_mode);
            INFO("f(x) = " << function << ", f'(x) is " << describe(sheet.lines()[1]));
            REQUIRE(sheet.lines()[1].has_curve());
            for (const double x : {-2.7, -0.6, 0.35, 1.3, 2.2}) {
                INFO("x = " << x);
                const double h = 1e-5;
                const double ahead = sheet.value_at(0, x + h);
                const double behind = sheet.value_at(0, x - h);
                const double slope = sheet.value_at(1, x);
                if (std::isnan(slope)) {
                    CHECK(std::isnan(sheet.slope_at(0, x)));
                    continue;
                }
                CHECK_THAT(sheet.slope_at(0, x), WithinRel(slope, 1e-12));
                if (std::isnan(ahead) || std::isnan(behind)) continue;  // no value near x
                const double expected = (ahead - behind) / (2 * h);
                CHECK_THAT(slope, WithinRel(expected, 1e-5) || WithinAbs(expected, 1e-7));
            }
        }
    }
}

// Curves of all kinds, for the next tests.
constexpr std::string_view kCurves[] = {
    "x^3 - 3x", "sin(3x)",   "x^2 sin(x)", "(x+1)/(x-1)", "x/(x^2+1)", "x^(1/3)",
    "2.5x^2",   "2^x",       "exp(-x^2)",  "x^x",         "log(x)",    "|x - 1|",
    "tan(x)",   "asin(x/4)", "atan(x)",    "root(x, 4)",  "x^-2",      "sin(x)^2",
    "x^(-1/3)", "cbrt(x^2)", "1/(1+e^-x)", "e^(2x)/x",    "3/(6x)",    "-x^2/(2x+1)",
};

TEST_CASE("Derivative: the text of the formula is read back as the same function") {
    for (const auto angle_mode : {expr::AngleMode::Radians, expr::AngleMode::Degrees}) {
        for (const std::string_view function : kCurves) {
            const std::string definition = "f(x) = " + std::string(function);
            const Line shown = sheet_of({definition, "f'(x)"}, angle_mode).lines()[1];
            INFO(definition << ", f'(x) is " << describe(shown));
            REQUIRE(!shown.result_text.empty());
            const Sheet sheet =
                sheet_of({definition, "f'(x)", "y = " + shown.result_text}, angle_mode);
            REQUIRE(sheet.lines()[2].has_curve());
            for (const double x : {-2.7, -0.6, 0.35, 1.3, 2.2}) {
                INFO("x = " << x);
                const double derivative = sheet.value_at(1, x);
                const double read_back = sheet.value_at(2, x);
                if (std::isnan(sheet.value_at(0, x))) {
                    // 1/(x ln(10)) alone does not know that it comes from log(x).
                    CHECK(std::isnan(derivative));
                } else if (std::isnan(derivative)) {
                    CHECK(std::isnan(read_back));
                } else {
                    CHECK_THAT(read_back, WithinRel(derivative, 1e-12));
                }
            }
        }
    }
}

TEST_CASE("Derivative: no value where the function has none") {
    // 1/x, the derivative of ln(x), has values for x < 0, and that of x/x is 0, even at 0.
    struct Case {
        std::string function;
        std::vector<double> without;
        double with;
        double slope;  // there
    };
    const Case cases[] = {
        {"ln(x)", {-2, -1, 0}, 2, 0.5},
        {"log(x)", {-2, -1, 0}, 2, 0.5 / std::log(10.0)},
        {"x/x", {0}, 2, 0},
        {"ln(x + 1) + x", {-3, -1}, 1, 1.5},
        {"ln(sin(x))", {-1, 0, 4}, 1, 1 / std::tan(1.0)},
        {"sqrt(x) sqrt(x)", {-4, -1}, 4, 1},
        {"(x^2 - x)/x", {0}, 3, 1},
        {"x + 0 asin(x)", {-1.5, 2}, 0.5, 1},
        {"x + ln(-1)", {-1, 0, 1}, 5, std::numeric_limits<double>::quiet_NaN()},
        {"g(2x) + x", {-1, 0}, 2, 1.5},  // with g(t) = ln(t)
        {"x + 1^x", {}, 3, 1},
    };
    for (const Case& c : cases) {
        INFO(c.function);
        const Sheet sheet = sheet_of({"g(t) = ln(t)", "f(x) = " + c.function, "f'(x)", "f''(x)"});
        REQUIRE(sheet.lines()[3].has_curve());
        for (const double x : c.without) {
            INFO("x = " << x);
            REQUIRE(std::isnan(sheet.value_at(1, x)));
            CHECK(std::isnan(sheet.value_at(2, x)));
            CHECK(std::isnan(sheet.value_at(3, x)));
            CHECK(std::isnan(sheet.slope_at(1, x)));
        }
        if (std::isnan(c.slope)) {
            CHECK(std::isnan(sheet.value_at(2, c.with)));
        } else {
            CHECK_THAT(sheet.value_at(2, c.with), WithinAbs(c.slope, 1e-15));
            CHECK_THAT(sheet.slope_at(1, c.with), WithinAbs(c.slope, 1e-15));
        }
    }
    // The formula stays as it is, and so does what a copy gives.
    const Sheet log = sheet_of(
        {"f(x) = ln(x)", "f'(x)", "f'(-1)", "∫(f'(x), -2, -1)", "f'(x) = -2", "f'(x) = 2"});
    CHECK(log.lines()[1].result_text == "1/x");
    CHECK(log.lines()[1].copies == Texts{"1/x"});
    CHECK(message(log.lines()[2]) == "f'(−1): ln needs a number greater than 0, but x is −1");
    CHECK_FALSE(log.lines()[3].value.has_value());
    CHECK(log.lines()[4].result_text == "No solution");
    CHECK(log.lines()[5].result_text == "x = 1/2 = 0.5");
    // What has a value everywhere is not added: with the x of x + cos(x), this has no period.
    CHECK(last_line({"f(x) = x + cos(x)", "f'(x) = 0"}).result_text == "x = π/2 + 2kπ; k ∈ ℤ");
    CHECK(last_line({"g(t) = t + tan(t)", "f(x) = g(2x) - x", "f'(x) = 3"}).result_text ==
          "x = kπ/2; k ∈ ℤ");
    CHECK(last_line({"f(x) = ln(sin(x))", "f'(x) = 0"}).result_text == "x = π/2 + 2kπ; k ∈ ℤ");
}

TEST_CASE("Derivative: degrees") {
    const auto shown = [](const std::string& function) {
        const Sheet sheet = sheet_of({"f(x) = " + function, "f'(x)"}, expr::AngleMode::Degrees);
        const Line& line = sheet.lines()[1];
        REQUIRE(line.result.has_value());
        return latex(*line.result);
    };
    CHECK(shown("sin(x)") == "\\frac{\\pi\\,\\cos(x)}{180}");
    CHECK(shown("sin(2x)") == "\\frac{\\pi\\,\\cos(2x)}{90}");
    CHECK(shown("asin(x)") == "\\frac{180}{\\pi\\,\\sqrt{1 - x^{2}}}");
    CHECK(shown("x^2") == "2x");
    // In degrees, sin has the slope π/180 at 0: one degree is that much of a radian.
    const Sheet sheet = sheet_of({"f(x) = sin(x)", "f'(0)"}, expr::AngleMode::Degrees);
    REQUIRE(sheet.lines()[1].value.has_value());
    CHECK_THAT(*sheet.lines()[1].value, WithinRel(std::numbers::pi / 180, 1e-15));
}

// 1/3.3 is shown as 0.303030303, but it is calculated with all its digits.
TEST_CASE("Derivative: decimals keep their digits") {
    const Sheet sheet = sheet_of({"f(x) = (x/88.6)^2 - x", "f'(x) = 0", "f''(1)",
                                  "g(x) = (x/3.3)^3 - 0.7x", "g''(5)", "g'(x) = 0"});
    CHECK(describe(sheet.lines()[1]) == "equation x = 3924.98");
    CHECK_THAT(*sheet.lines()[2].value, WithinRel(2 / (88.6 * 88.6), 1e-15));
    CHECK_THAT(*sheet.lines()[4].value, WithinRel(30 / (3.3 * 3.3 * 3.3), 1e-15));
    CHECK(describe(sheet.lines()[5]) == "equation x = -2.895738248; x = 2.895738248");
}

TEST_CASE("Derivative: f'', f'(2), and what cannot be done") {
    const Sheet sheet = sheet_of({
        "a = 3",             // 0
        "f(x) = x^3 - a x",  // 1
        "f''(x)",            // 2
        "f'''(x)",           // 3
        "f''''(x)",          // 4
        "f'(2)",             // 5
        "f''(2) + f'(1)",    // 6
        "g(x) = f'(x) + 1",  // 7
        "g'(x)",             // 8
        "g(2)",              // 9
        "f'(x) = 2",         // 10: an equation
        "h'(x)",             // 11
        "k(x) = k'(x)",      // 12
        "m(x) = |x|",        // 13
        "m'(0)",             // 14
        "y = 3x^2",          // 15
        "p(x) = 2x",         // 16
        "p'''''''''(x)",     // 17
    });
    const Texts described = describe(sheet);
    CHECK(described[2] == "curve 6x");
    CHECK(described[3] == "curve 6");
    CHECK(described[4] == "curve 0");
    CHECK(described[5] == "number 9");
    CHECK(described[6] == "number 12");
    CHECK(described[7] == "function");
    CHECK(described[8] == "curve f''(x)");
    CHECK(described[9] == "number 10");
    CHECK(described[10] == "equation x = -√15/3 ≈ -1.290994449; x = √15/3 ≈ 1.290994449");
    CHECK(described[11] == "unfinished: h is not defined. Write h(x) = … on another line");
    CHECK(described[12].starts_with("wrong: "));
    CHECK(described[14] == "wrong: m'(0): Division by zero, because |x| is 0");
    CHECK(described[17] == "curve 0");
    // The slope of a curve without a name, and of what has no slope
    CHECK(sheet.slope_at(15, 2) == 12);
    CHECK(std::isnan(sheet.slope_at(13, 0)));
    CHECK(std::isnan(sheet.slope_at(0, 0)));  // a = 3 has no curve
}

TEST_CASE("Derivative: h'(t) and h(t)/2 are curves where another line has h(t) = …") {
    const std::string ball = "h(t) = 5t - 4.9t^2";
    struct Example {
        Texts lines;  // the last one is looked at
        std::string_view line;
    };
    const Example examples[] = {
        {{ball, "h'(t)"}, "curve 5 - 9.8t"},
        {{ball, "h''(t)"}, "curve -9.8"},
        {{"v0 = 24", "h(t) = v0 t - 4.9t^2", "h'(t)"}, "curve v0 - 9.8t"},
        {{"r(theta) = 1 + cos(theta)", "r'(theta)"}, "curve -sin(theta)"},
        {{"y(t) = 3t^2", "y'(t)"}, "curve 6t"},
        {{ball, "h(t)"}, "curve"},
        {{ball, "h(t)/2 + t"}, "curve"},
        {{ball, "y = h(t)"}, "curve"},
        {{ball, "k(t) = t + 1", "h(k(t))"}, "curve"},
        // Something else says what t is, or nothing does.
        {{ball, "t = 1", "h'(t)"}, "number -4.8"},
        {{"f(x) = x^2", "f'(t)"}, "unfinished: t is not defined"},
        {{ball, "h(x) + h(t)"}, "unfinished: t is not defined"},
        {{ball, "h(t) + a"}, "unfinished: a is not defined"},
        {{ball, "q(u) = u^2", "h(t) + q(u)"}, "unfinished: t and u are not defined"},
        {{ball, "v = h'(t)"}, "unfinished: For a function, write v(t) = …"},
        {{ball, "f(x) = h(t)"}, "unfinished: t is not defined"},
        {{"y(t) = 3t^2", "y(t)"}, "unfinished: t is not defined"},
    };
    for (const Example& example : examples) {
        INFO("line: " << example.lines.back());
        CHECK(describe(last_line(example.lines)) == example.line);
    }
    // It does not matter which line is first.
    CHECK(describe(sheet_of({"h'(t)", ball}).lines()[0]) == "curve 5 - 9.8t");
    const Sheet sheet = sheet_of({ball, "h'(t)", "h(t)/2 + t"});
    CHECK(sheet.lines()[1].curve_name == "h'");
    CHECK(sheet.lines()[1].parameter == "t");
    CHECK_THAT(sheet.value_at(1, 0.3), WithinRel(5 - 9.8 * 0.3, 1e-12));
    CHECK_THAT(sheet.value_at(2, 0.3), WithinRel((5 * 0.3 - 4.9 * 0.09) / 2 + 0.3, 1e-12));
}

TEST_CASE("Derivative: y', where another line says what y is") {
    const Sheet sheet = sheet_of({
        "y' + 1",        // 0: no line above says it, so the nearest one below does
        "y = x^3",       // 1
        "y'",            // 2
        "y''",           // 3
        "y'(2)",         // 4
        "y(2)",          // 5
        "y' = 12",       // 6
        "y = sin(2x)",   // 7
        "x^2",           // 8: this does not say what y is
        "y'",            // 9
        "a = y'(0)",     // 10
        "x y' - 2xy'",   // 11: xy' is x times y'
        "g(x) = y'^2",   // 12
        "g'(x)",         // 13
        "y = y' + 1",    // 14: this uses the y of line 7, so it is not the y of other lines
        "y'",            // 15
        "y(y + 1) = 6",  // 16: here y is the unknown
        "2y + 3 = 11",   // 17
        "y(x + 1)",      // 18: it could be y times x + 1
    });
    const Texts expected{
        "curve",
        "curve",
        "curve 3x^2",
        "curve 6x",
        "number 12",
        "number 8",
        "equation x = -2; x = 2",
        "curve",
        "curve",
        "curve 2cos(2x)",
        "variable 2",
        "curve",
        "function",
        "curve 2y'(x) y''(x)",
        "curve",
        "curve 2cos(2x)",
        "equation y = -3; y = 2",
        "equation y = 4",
        "unfinished: y can only be at the start of a line, as in y = x^2",
    };
    CHECK(describe(sheet) == expected);
    const std::vector<Line>& lines = sheet.lines();
    CHECK(lines[0].y_line == 1);
    CHECK(lines[4].y_line == 1);
    CHECK(lines[6].y_line == 1);
    CHECK(lines[9].y_line == 7);
    CHECK(lines[14].y_line == 7);
    CHECK(lines[15].y_line == 7);
    CHECK_FALSE(lines[1].y_line);
    CHECK_FALSE(lines[17].y_line);
    CHECK(lines[1].curve_name.empty());
    CHECK(lines[3].curve_name == "y''");
    CHECK(latex(*lines[2].formula) == "y'");
    CHECK(latex(*lines[4].formula) == "y'(2)");
    CHECK(latex(*lines[11].formula) == "xy' - 2xy'");
    CHECK(sheet.value_at(2, 2) == 12);
    CHECK_THAT(sheet.value_at(13, 0.3), WithinRel(-8 * std::sin(1.2), 1e-12));
    // y′(x + 1) would be y′ at x + 1.
    CHECK(latex(*sheet_of({"y = x^2", "y' * (x + 1)"}).lines()[1].formula) == "y' \\cdot (x + 1)");

    const std::string nothing =
        "unfinished: For y', another line has to say what y is, as in y = x^2";
    CHECK(describe(sheet_of({"y'"})) == Texts{nothing});
    CHECK(describe(sheet_of({"y = y' + 1"})) == Texts{nothing});
    CHECK(describe(sheet_of({"y = x^2 +", "y'"})) ==
          Texts{"unfinished: Something is missing after +", "unfinished: y has no value yet"});
    CHECK(describe(sheet_of({"y = f(x)", "f(x) = y'"})).back() ==
          "wrong: y and f need each other, so none has a value");
    CHECK(describe(sheet_of({"y = 1/x", "y'(0)"})).back() ==
          "wrong: y'(0): Division by zero, because x is 0");
    CHECK(describe(sheet_of({"y(t) = 4.9t^2", "y'(3)", "y'"})) ==
          Texts{"curve", "number 29.4", "curve 9.8x"});
    CHECK(describe(Sheet({"y = sin(x)", "y'"}, expr::AngleMode::Degrees)).back() ==
          "curve pi cos(x)/180");
}

TEST_CASE("Derivative: (x^2)', of what is in the parentheses") {
    struct Example {
        std::string_view text;
        std::string_view line;
    };
    const Example examples[] = {
        {"(x^2)'", "curve 2x"},
        {"(x^2)''", "curve 2"},
        {"(x^2 - 3x)' = 0", "equation x = 3/2 = 1.5"},
        {"sin(x)'", "curve cos(x)"},
        {"|x|'", "curve x/|x|"},
        {"f(x) = (x^3)' + x", "function"},
        {"((x^3)' + x)'", "curve 6x + 1"},
        {"s(t) = (4.9t^2)'", "function 9.8t"},
        {"(5)'", "number 0"},
        {"∫((x^3)', 0, 2)", "number 8"},
        {"∫((t^3)', 0, 2)", "number 8"},
        {"(x^2)' * (x+1)", "curve"},
        {"(t^2)'", "wrong: This derivative is by x. For one by t, write f(t) = …, then f'(t)"},
        {"(x^2)'(3)",
         "wrong: For the derivative at 3, write f(x) = x^2, then f'(3). To multiply, write a *"},
        {"(x)''''''''''", "wrong: A function can have at most 9 ', as in f''(x)"},
    };
    for (const Example& example : examples) {
        INFO("line: " << example.text);
        CHECK(describe(last_line({std::string(example.text)})) == example.line);
    }
    CHECK(describe(
              sheet_of({"a = 3", "h(x) = a x^2", "(h(x) + a x)'", "f(x) = (x^3)' + a", "f'(x)"})) ==
          Texts{"variable", "function", "curve h'(x) + a", "function", "curve 6x"});
    CHECK(latex(*last_line({"(x^2)'"}).formula) == "(x^{2})'");
    CHECK(latex(*last_line({"2(x^2)''"}).formula) == "2(x^{2})''");
}

TEST_CASE("Derivative: a new line for the derivative or the integral of a curve") {
    struct Example {
        Texts lines;  // the curve is on the last one
        std::string_view derivative;
        std::string_view integrand;
    };
    const Example examples[] = {
        {{"f(x) = x^2"}, "f'(x)", "f(x)"},
        {{"s(t) = 4.9t^2"}, "s'(t)", "s(t)"},
        {{"s(t) = 4.9t^2", "s'(t)"}, "s''(t)", "s'(t)"},
        {{"t = 2", "s(t) = 4.9t^2"}, "s'(x)", "s(x)"},  // s'(t) is s'(2) there
        {{"f(x) = x^2", "f'(x)"}, "f''(x)", "f'(x)"},
        {{"f(x) = x^2", "y = f(x)"}, "f'(x)", "f(x)"},
        {{"f(x) = x^2", "f(2x)"}, "(f(2x))'", "f(2x)"},
        {{"y = x^2"}, "y'", "y"},
        {{"y(t) = 4.9t^2"}, "y'", "y"},
        {{"y = x^2", "y'"}, "y''", "y'"},
        {{"y = x^2", "y = y' + 1"}, "(y' + 1)'", "y' + 1"},
        {{"x^2 - 2"}, "(x^2 - 2)'", "x^2 - 2"},
        {{" x^2 = "}, "(x^2)'", "x^2"},
        {{"y = x^2", "y(2) x = "}, "(y(2) x)'", "y(2) x"},
        {{"y = x^2", "y' y' ="}, "(y' y')'", "y' y'"},
        {{"sin(x"}, "(sin(x))'", "sin(x)"},
        {{"(x+1)(x-1)"}, "((x+1)(x-1))'", "(x+1)(x-1)"},
        {{"(x+1)"}, "(x+1)'", "(x+1)"},
        {{"(x^2)'"}, "(x^2)''", "(x^2)'"},
        {{"sin(x)'"}, "sin(x)''", "sin(x)'"},
        {{"5", "*x"}, "(Ans*x)'", "Ans*x"},
        // There are at most 9 '
        {{"f(x) = x^2", "f'''''''''(x)"}, "", "f'''''''''(x)"},
        {{"(x^2)'''''''''"}, "", "(x^2)'''''''''"},
        // No curve
        {{"a = 3"}, "", ""},
        {{"x^2 = 2"}, "", ""},
        {{"∫(x, 0, 1)"}, "", ""},
        {{"y ="}, "", ""},
        // No value for any x
        {{"y = x/0"}, "", ""},
        {{"y = 1/x", "y = y(0) + x"}, "", ""},
    };
    for (const Example& example : examples) {
        INFO("line: " << example.lines.back());
        const Sheet sheet = sheet_of(example.lines);
        const std::size_t i = example.lines.size() - 1;
        CHECK(sheet.derivative_text(i) == example.derivative);
        CHECK(sheet.integrand_text(i) == example.integrand);
        if (example.derivative.empty()) continue;
        Texts more = example.lines;
        more.push_back(sheet.derivative_text(i));
        more.push_back("∫(" + sheet.integrand_text(i) + ", 1, 2)");
        const Sheet after = sheet_of(more);
        INFO(describe(after.lines()[i + 1]) << "; " << describe(after.lines()[i + 2]));
        REQUIRE(after.lines()[i + 1].has_curve());
        CHECK_THAT(after.value_at(i + 1, 1.7), WithinRel(sheet.slope_at(i, 1.7), 1e-12));
        CHECK(after.integrand_at(i + 2, 1.7) == sheet.value_at(i, 1.7));
    }
    // The same curve written in three ways has the same derivative, as a formula and as a curve.
    for (const auto angle_mode : {expr::AngleMode::Radians, expr::AngleMode::Degrees}) {
        for (const std::string_view curve : kCurves) {
            INFO("curve: " << curve);
            const std::string text(curve);
            const Sheet sheet = sheet_of({"f(x) = " + text, "f'(x)", "y = " + text, "y'", text,
                                          sheet_of({text}, angle_mode).derivative_text(0)},
                                         angle_mode);
            const std::vector<Line>& lines = sheet.lines();
            CHECK(!lines[1].result_text.empty());
            CHECK(lines[3].result_text == lines[1].result_text);
            CHECK(lines[5].result_text == lines[1].result_text);
            for (const double x : {-2.7, -0.6, 0.0, 0.35, 1.0, 1.3, 2.2}) {
                INFO("x = " << x);
                const double slope = sheet.slope_at(0, x);
                for (const std::size_t i : {1U, 3U, 5U}) {
                    const double value = sheet.value_at(i, x);
                    CHECK((value == slope || (std::isnan(value) && std::isnan(slope))));
                }
            }
        }
    }
}

TEST_CASE("Derivative: nothing takes forever") {
    // Each derivative of a product of n parts is a sum of n products, so the steps grow fast.
    const Sheet sheet =
        sheet_of({"f(x) = sin(x) cos(x) tan(x) exp(x) ln(x) sqrt(x) x^x atan(x)", "f'''''''''(x)"});
    const Line& line = sheet.lines()[1];
    INFO(describe(line));
    CHECK((line.kind == LineKind::Curve ||
           line.problem.message == "The derivative of f takes too long to calculate"));
    // With the places where its 300 logarithms have no value, this one would be too long.
    std::string g = "g(x) = ln(x + 1)";
    std::string f = "f(x) = g(x)";
    for (int k = 2; k <= 10; ++k) g += std::format(" + ln(x + {})", k);
    for (int k = 2; k <= 30; ++k) f += std::format(" + g({}x)", k);
    const Sheet long_one = sheet_of({g, f, "f'(x)"});
    double slope = 0;
    for (int i = 1; i <= 30; ++i) {
        for (int k = 1; k <= 10; ++k) slope += i / (i * 2.0 + k);
    }
    CHECK_THAT(long_one.value_at(2, 2), WithinRel(slope, 1e-12));
}

TEST_CASE("Derivative: names") {
    CHECK(sheet::split_derivative_name("f").order == 0);
    CHECK(sheet::split_derivative_name("f''").order == 2);
    CHECK(sheet::split_derivative_name("f''").function == "f");
    CHECK(sheet::split_derivative_name("v_max'").function == "v_max");
}

TEST_CASE("Points: zeros, maxima and minima") {
    CHECK(points_of({"x^3 - 3x"}) == Texts{"zero -1.73205080757 0", "max -1 2", "zero 0 0",
                                           "min 1 -2", "zero 1.73205080757 0"});
    CHECK(points_of({"x^2 - 4"}) == Texts{"zero -2 0", "min 0 -4", "zero 2 0"});
    CHECK(points_of({"(x-1)^2 (x+2)"}) ==
          Texts{"zero -2 0", "max -1 4", "zero 1 0", "min 1 0"});  // it touches the axis at 1
    CHECK(points_of({"x^8"}) == Texts{"zero 0 0", "min 0 0"});
    CHECK(points_of({"|x|"}) == Texts{"zero 0 0", "min 0 0"});
    CHECK(points_of({"1/(x^2+1)"}) == Texts{"max 0 1"});
    // Where a curve ends at 0
    CHECK(points_of({"sqrt(x)"}) == Texts{"zero 0 0"});
    CHECK(points_of({"sqrt(9 - x^2)"}) == Texts{"zero -3 0", "max 0 3", "zero 3 0"});
    CHECK(points_of({"root(x, 4)"}) == Texts{"zero 0 0"});
    // sin: π to the last digit
    const Texts sine = points_of({"sin(x)"});
    REQUIRE(sine.size() == 13);
    CHECK(sine[0] == "zero -9.42477796077 0");
    CHECK(sine[1] == "min -7.85398163397 -1");
    CHECK(sine[7] == "max 1.57079632679 1");
    // In degrees
    CHECK(points_of({"sin(x)"}, {0}, {}, expr::AngleMode::Degrees, -100, 300) ==
          Texts{"min -90 -1", "zero 0 0", "max 90 1", "zero 180 0", "min 270 -1"});
}

TEST_CASE("Points: a jump is no point") {
    const Texts tangent = points_of({"tan(x)"});
    CHECK(tangent == Texts{"zero -9.42477796077 0", "zero -6.28318530718 0",
                           "zero -3.14159265359 0", "zero 0 0", "zero 3.14159265359 0",
                           "zero 6.28318530718 0", "zero 9.42477796077 0"});
    CHECK(points_of({"1/x"}).empty());
    CHECK(points_of({"1/x^2"}).empty());
    CHECK(points_of({"x/|x|"}).empty());
    CHECK(points_of({"ln(x)"}) == Texts{"zero 1 0"});
    CHECK(points_of({"e^x"}).empty());
}

TEST_CASE("Points: flat curves, and curves that wave too fast") {
    CHECK(points_of({"sin(x)^2 + cos(x)^2 - 1"}).empty());  // 0, except for rounding
    CHECK(points_of({"y = 0"}).empty());
    CHECK(points_of({"y = 2"}).empty());
    CHECK(points_of({"|x| - x"}) == Texts{});  // 0 from 0 on, which is no point of its own
    for (const std::string_view kind : {"zero", "max", "min"}) {
        const Texts waves = points_of({"sin(100x)"});
        const auto count = std::ranges::count_if(
            waves, [kind](const std::string& point) { return point.starts_with(kind); });
        CHECK(count <= static_cast<std::ptrdiff_t>(sheet::kMostPoints));
    }
}

TEST_CASE("Points: where curves cross") {
    const Texts lines{"x^2", "x + 2", "2x - 1", "tan(x)", "1/x", "f(x) = x^2", "f(x)"};
    // The points of x^2 first, then where it crosses x + 2
    CHECK(points_of(lines, {0}, {1}) ==
          Texts{"zero 0 0", "min 0 0", "cross -1 1 (0 1)", "cross 2 4 (0 1)"});
    const auto crossings = [&](std::vector<std::size_t> lines_of, std::vector<std::size_t> others) {
        Texts found = points_of(lines, std::move(lines_of), std::move(others));
        std::erase_if(found, [](const std::string& point) { return !point.starts_with("cross"); });
        return found;
    };
    CHECK(crossings({0}, {1}) == Texts{"cross -1 1 (0 1)", "cross 2 4 (0 1)"});
    CHECK(crossings({0}, {2}) == Texts{"cross 1 1 (0 2)"});  // they touch
    // tan(x) and 1/x cross between their jumps, never at them
    const Texts crossed = crossings({3}, {4});
    CHECK(crossed.size() == 8);
    CHECK(crossed[4] == "cross 0.860333589019 1.16233983278 (3 4)");
    // The same curve twice has no crossings
    CHECK(crossings({0}, {5, 6}).empty());
    CHECK(crossings({5}, {6}).empty());
    // Each pair once, with the lower line first
    CHECK(crossings({0, 1}, {0, 1}) == Texts{"cross -1 1 (0 1)", "cross 2 4 (0 1)"});
    CHECK(crossings({1}, {0}) == Texts{"cross -1 1 (0 1)", "cross 2 4 (0 1)"});
}

TEST_CASE("Points: curves that only touch") {
    const std::string_view touching[] = {
        "(x - 0.37)^2",
        "1000(x - 0.37)^2",
        "0.001(x - 0.37)^2",
        "(x - 0.37)^4",
        "|x - 0.37|",  // a corner
        "50|x - 0.37|",
        "sqrt(|x - 0.37|)",  // a tip; a sharper one is taken for a jump
        "1 - cos(x/4 - 0.0925)",
        "1 - e^(-(50(x - 0.37))^2)",  // as narrow as the steps of the search
        "1 - 1/(1 + (30(x - 0.37))^2)",
    };
    const sheet::Search search{.from = -10.03, .to = 9.99, .count = 1000, .y_scale = 10};
    for (const std::string_view f : touching) {
        for (const std::string_view line : {"0x", "2", "3x - 40"}) {
            for (const char sign : {'+', '-'}) {
                const Sheet sheet = sheet_of({std::format("g(x) = {}", line),
                                              std::format("y = g(x) {} ({})", sign, f), "g(x)"});
                INFO(line << ' ' << sign << ' ' << f);
                auto found =
                    sheet.points(std::vector<std::size_t>{1}, std::vector<std::size_t>{2}, search);
                std::erase_if(found, [](const sheet::SpecialPoint& point) {
                    return point.kind != sheet::PointKind::Intersection;
                });
                REQUIRE(found.size() == 1);
                CHECK_THAT(found[0].x, WithinAbs(0.37, 1e-4));
                CHECK_THAT(found[0].y, WithinAbs(sheet.value_at(2, 0.37), 1e-3));
            }
        }
    }
    // Next to each other, but a millionth apart
    CHECK(points_of({"(x - 0.37)^2 + 10^-6", "0x"}, {0}, {1}).size() == 1);  // only the minimum
}

TEST_CASE("Points: many curves at once have the same points as two at a time") {
    const Sheet sheet =
        sheet_of({"x", "x^2", "1/(x - 0.173)", "x", "(x - 0.37)^2", "0x", "tan(x)", "sqrt(x)",
                  "(x^2 - 1)^2", "2x - 1", "3cos(5x)", "∫(x, 0, 1)", "ln(x) + 1", "1/x", "7"});
    std::vector<std::size_t> all(sheet.lines().size());
    std::iota(all.begin(), all.end(), std::size_t{0});
    const std::vector<std::size_t> some{5, 2, 0, 2, 11, 6, 14, 4, 1, 3};  // in any order, one twice
    for (const std::size_t count :
         {std::size_t{2}, std::size_t{3}, std::size_t{100}, std::size_t{1500}}) {
        INFO(count << " steps");
        const sheet::Search search{.from = -2.13, .to = 2.01, .count = count, .y_scale = 4};
        // The points of each line first, then those of each pair, once
        std::vector<sheet::SpecialPoint> expected;
        for (const std::size_t i : some) {
            for (const auto& point : sheet.points(std::vector{i}, {}, search)) {
                expected.push_back(point);
            }
        }
        std::vector<std::pair<std::size_t, std::size_t>> seen;
        for (const std::size_t i : some) {
            for (const std::size_t j : all) {
                const std::pair<std::size_t, std::size_t> pair = std::minmax(i, j);
                if (i == j || std::ranges::contains(seen, pair)) continue;
                seen.push_back(pair);
                for (const auto& point : sheet.points(std::vector{i}, std::vector{j}, search)) {
                    if (point.kind == sheet::PointKind::Intersection) expected.push_back(point);
                }
            }
        }
        const std::vector<sheet::SpecialPoint> found = sheet.points(some, all, search);
        CHECK(found.empty() == (count == 2));
        CHECK(std::ranges::equal(found, expected, [](const auto& a, const auto& b) {
            return a.kind == b.kind && a.line == b.line && a.other == b.other && a.x == b.x &&
                   a.y == b.y;
        }));
    }
}

TEST_CASE("Curve: ends where the function ends") {
    // √x starts at (0, 0), and not at the first of the equal steps after 0.
    const auto root = curve_of("sqrt(x)", -9.99, 10.01);
    REQUIRE(root.size() == 1);
    CHECK(root[0].front().x >= 0);
    CHECK(root[0].front().x < 1e-12);
    CHECK(root[0].front().y < 1e-6);

    const auto half_circle = curve_of("sqrt(4-x^2)", -9.99, 10.01);
    REQUIRE(half_circle.size() == 1);
    CHECK_THAT(half_circle[0].front().x, WithinRel(-2.0, 1e-9));
    CHECK_THAT(half_circle[0].back().x, WithinRel(2.0, 1e-9));

    // ln(x) goes far down near 0.
    const auto logarithm = curve_of("ln(x)", -9.99, 10.01);
    REQUIRE(logarithm.size() == 1);
    CHECK(logarithm[0].front().y < -25);

    CHECK(curve_of("sqrt(-1-x^2)").empty());
}

TEST_CASE("Curve: is cut where it jumps, and only there") {
    // 1/x has a pole at 0, whether one of the steps is exactly there or not.
    for (const double shift : {0.0, 0.003}) {
        const auto hyperbola = curve_of("1/x", -10 + shift, 10 + shift);
        REQUIRE(hyperbola.size() == 2);
        CHECK(hyperbola[0].back().x < 0);
        CHECK(hyperbola[0].back().y < -1e9);
        CHECK(hyperbola[1].front().x > 0);
        CHECK(hyperbola[1].front().y > 1e9);
    }
    CHECK(curve_of("tan(x)", -10, 10).size() == 7);  // poles at ±pi/2, ±3pi/2 and ±5pi/2
    // A step from -1 to 1.
    const auto step = curve_of("|x-0.005|/(x-0.005)");
    REQUIRE(step.size() == 2);
    CHECK(step[0].back().y == -1);
    CHECK(step[1].front().y == 1);

    // These are steep, but in one piece.
    for (const char* text : {"x^3", "atan(1000000x)", "cbrt(x)", "x^(1/9)", "e^x", "100sin(50x)"}) {
        INFO("text: " << text);
        CHECK(curve_of(text).size() == 1);
    }
    // All of a curve is there: the points at equal distances, from the first to the last.
    const auto parabola = curve_of("x^2");
    CHECK(parabola[0].size() == 1001);
    CHECK(parabola[0].front().x == -10);
    CHECK(parabola[0].back().x == 10);
}

TEST_CASE("Curve: the range to show") {
    struct Example {
        std::string_view text;
        double low;
        double high;
    };
    const Example all_of_it[] = {
        {"x^2", 0, 100},      {"x^3 - 4x", -960, 960}, {"y = 3", 3, 3},
        {"sin(x)", -1, 1},    {"sqrt(x)", 0, 3.163},   {"e^x", 0, 22027},
        {"e^(-10x^2)", 0, 1}, {"x^7", -1e7, 1e7},      {"100 + x", 90, 110},
    };
    for (const Example& example : all_of_it) {
        INFO("text: " << example.text);
        const Range range = good_range_of(std::string(example.text));
        const double size = std::max(example.high - example.low, 1.0);
        CHECK(std::fabs(range.low - example.low) < 0.001 * size);
        CHECK(std::fabs(range.high - example.high) < 0.001 * size);
    }
    // Not all of a curve that goes to infinity.
    for (const char* text : {"1/x", "1/(x-3.02)", "tan(x)", "1/x^2", "ln(|x|)"}) {
        INFO("text: " << text);
        const Range range = good_range_of(text);
        CHECK(range.low > -50);
        CHECK(range.high < 50);
        CHECK(range.high - range.low > 1);
    }
    CHECK_FALSE(sheet_of({"sqrt(-1-x^2)"}).good_range(0, -10, 10).has_value());
    CHECK_FALSE(sheet_of({"2+3"}).good_range(0, -10, 10).has_value());  // not a curve
}

TEST_CASE("Exact: the numbers that a textbook writes exactly") {
    using std::numbers::pi;
    struct Example {
        std::string_view text;
        double value;
        std::string_view exact;  // as a result writes it
        std::string_view input;  // as it could be typed
    };
    const Example examples[] = {
        {"sqrt(18)", std::sqrt(18.0), "3√2", "3sqrt(2)"},
        {"sin(pi/4)", std::sin(pi / 4), "√2/2", "sqrt(2)/2"},
        {"cos(pi/6)", std::cos(pi / 6), "√3/2", "sqrt(3)/2"},
        {"tan(pi/3)", std::tan(pi / 3), "√3", "sqrt(3)"},
        {"-2sqrt(3)", -2 * std::sqrt(3.0), "-2√3", "-2sqrt(3)"},
        {"sqrt(1000)", std::sqrt(1000.0), "10√10", "10sqrt(10)"},
        {"tan(pi/8)", std::tan(pi / 8), "-1 + √2", "-1+sqrt(2)"},
        {"1/(1 + sqrt(2))", 1 / (1 + std::sqrt(2.0)), "-1 + √2", "-1+sqrt(2)"},
        {"cos(pi/5)", std::cos(pi / 5), "(1 + √5)/4", "(1+sqrt(5))/4"},
        {"(1 + sqrt(5))/2", (1 + std::sqrt(5.0)) / 2, "(1 + √5)/2", "(1+sqrt(5))/2"},
        {"(-3 + sqrt(65))/4", (-3 + std::sqrt(65.0)) / 4, "(-3 + √65)/4", "(-3+sqrt(65))/4"},
        {"(-3 - sqrt(65))/4", (-3 - std::sqrt(65.0)) / 4, "(-3 - √65)/4", "(-3-2sqrt(65))/4"},
        {"pi/4", pi / 4, "π/4", "pi/4"},
        {"asin(1/2)", std::asin(0.5), "π/6", "pi/6"},
        {"acos(-1/2)", std::acos(-0.5), "2π/3", "2pi/3"},
        {"4 atan(1)", 4 * std::atan(1.0), "π", "pi"},
        {"-pi/2", -pi / 2, "-π/2", "-pi/2"},
        {"ln(8)/ln(2)", std::log(8.0) / std::log(2.0), "3", "3"},
        {"1/3 + 1/4", 1.0 / 3 + 1.0 / 4, "7/12", "7/12"},
        {"1/4 - 5/2", 0.25 - 2.5, "-9/4", "-9/4"},
        {"0.1 + 0.2", 0.1 + 0.2, "3/10", "3/10"},
        {"0", 0, "0", "0"},
        // The largest with a root and a whole number: a solution of x² − 100x − 100 = 0
        {"50 + 10sqrt(26)", 50 + 10 * std::sqrt(26.0), "50 + 10√26", "50+10sqrt(26)"},
    };
    for (const Example& example : examples) {
        INFO("value: " << example.text);
        const std::optional<sheet::ExactNumber> exact = sheet::find_exact(example.value);
        REQUIRE(exact.has_value());
        CHECK(sheet::exact_text(*exact) == example.exact);
        if (example.text != "(-3 - sqrt(65))/4") CHECK(sheet::exact_input(*exact) == example.input);
        // What could be typed is the same number again.
        const Line typed = last_line({sheet::exact_input(*exact)});
        REQUIRE(typed.value.has_value());
        CHECK_THAT(*typed.value, WithinRel(example.value, 1e-15));
    }
    CHECK(sheet::exact_input(*sheet::find_exact((-3 - std::sqrt(65.0)) / 4)) == "(-3-sqrt(65))/4");
    CHECK(sheet::exact_text(*sheet::find_exact(-pi / 2), true) == "−π/2");

    // Decimals that are no such number
    const double none[] = {std::numbers::e,
                           std::sqrt(2.0) + std::sqrt(3.0),
                           pi * pi,
                           std::log(2.0),
                           std::sin(pi / 12),  // (√6 − √2)/4 has two roots
                           std::sqrt(1003.0),  // more than 1000 under the root
                           std::pow(2.0, 50),  // more than 6 digits
                           std::sqrt(2.0) + 1e-13,
                           1e307,  // 100 times this is infinite
                           std::numeric_limits<double>::lowest(),
                           std::numeric_limits<double>::denorm_min(),  // not 0π
                           std::numeric_limits<double>::quiet_NaN(),
                           std::numeric_limits<double>::infinity()};
    for (const double value : none) {
        INFO("value: " << value);
        CHECK_FALSE(sheet::find_exact(value).has_value());
    }
    // Within 10^-14 of √2 is √2: a decimal cannot tell them apart.
    CHECK(sheet::find_exact(std::sqrt(2.0) + 1e-15).has_value());

    // Random decimals are almost never taken for such a number: about 1 in 100000, from the
    // fractions, as with >Frac.
    std::mt19937_64 random(test_seed(20261221));
    std::uniform_real_distribution<double> between(-10, 10);
    int found = 0;
    for (int i = 0; i < 20000; ++i) found += sheet::find_exact(between(random)).has_value();
    CHECK(found <= 2);
}

TEST_CASE("Exact: a result shows the exact number, then the decimal") {
    struct Example {
        std::string_view text;
        std::string_view line;
    };
    const Example examples[] = {
        {"sqrt(18)", "number 3√2 ≈ 4.242640687"},
        {"1/3 + 1/4", "number 7/12 ≈ 0.5833333333"},
        {"sin(pi/4)", "number √2/2 ≈ 0.7071067812"},
        {"1/4 - 5/2", "number -9/4 = -2.25"},
        {"2/6", "number 1/3 ≈ 0.3333333333"},
        {"2^(1/2)", "number √2 ≈ 1.414213562"},
        {"pi*2", "number 2π ≈ 6.283185307"},
        {"a = sqrt(8)", "variable 2√2 ≈ 2.828427125"},
        // A decimal in the line: only decimals
        {"2.5 * 3", "number 7.5"},
        {"0.1 + 0.2", "number 0.3"},
        {"2e5/3", "number 66666.66667"},
        {"sqrt(18.0)", "number 4.242640687"},
        // Whole numbers, and numbers that are written exactly already
        {"sqrt(16)", "number 4"},
        {"ln(8)/ln(2)", "number 3"},
        {"sqrt(2)", "number 1.414213562"},
        {"3sqrt(2)", "number 4.242640687"},
        {"9/4", "number 2.25"},
        {"-9/4", "number -2.25"},
        {"1/3", "number 0.3333333333"},
        {"2pi", "number 6.283185307"},
        {"pi/6", "number 0.5235987756"},
        {"-sqrt(3)/2", "number -0.8660254038"},
        {"(1 + sqrt(5))/2", "number 1.618033989"},
        // No exact number
        {"e", "number 2.718281828"},
        {"sqrt(2) + sqrt(3)", "number 3.14626437"},
    };
    for (const Example& example : examples) {
        INFO("line: " << example.text);
        const Line line = last_line({std::string(example.text)});
        CHECK(describe(line) == example.line);
        // A copy of the result reads back as the same number: the exact one exactly, the
        // decimal to its 10 digits.
        REQUIRE(line.value.has_value());
        REQUIRE(!line.copies.empty());
        for (const std::string& copy : line.copies) {
            INFO("copy: " << copy);
            const Line read_back = last_line({copy});
            REQUIRE(read_back.value.has_value());
            const bool exact = line.copies.size() == 2 && copy == line.copies.front();
            CHECK_THAT(*read_back.value, WithinRel(*line.value, exact ? 1e-15 : 5e-10));
        }
    }
    CHECK(last_line({"sqrt(18)"}).copies == Texts{"3√2", "4.242640687"});
    CHECK(last_line({"1/4 - 5/2"}).copies == Texts{"-9/4", "-2.25"});
    CHECK(last_line({"2.5 * 3"}).copies == Texts{"7.5"});
    CHECK(sheet_of({"f(x) = x^3 - 3x", "f'(x)"}).lines()[1].copies == Texts{"3x^2 - 3"});
    CHECK(last_line({"f(x) = x^2"}).copies.empty());

    // Decimals come with the names that a line uses.
    CHECK(describe(sheet_of({"r = 2", "pi r^2"}))[1] == "number 4π ≈ 12.56637061");
    CHECK(describe(sheet_of({"r = 3.7", "pi r^2"}))[1] == "number 43.00840343");
    CHECK(describe(sheet_of({"f(x) = x/2", "f(1/3)"}))[1] == "number 1/6 ≈ 0.1666666667");
    CHECK(describe(sheet_of({"f(x) = 0.5x", "f(1/3)"}))[1] == "number 0.1666666667");
    CHECK(describe(sheet_of({"f(x) = 0.5x", "f'(1/3)"}))[1] == "number 0.5");
    CHECK(describe(sheet_of({"f(x) = x^3", "f'(1/3)"}))[1] == "number 1/3 ≈ 0.3333333333");
    CHECK(describe(sheet_of({"1/2", "*1/3"}))[1] == "number 1/6 ≈ 0.1666666667");
    CHECK(describe(sheet_of({"0.5", "*1/3"}))[1] == "number 0.1666666667");
    const Sheet names = sheet_of({"a = 2.5", "b = a + 1", "c = 3", "b c", "c/7"});
    CHECK(names.lines()[0].decimal);
    CHECK(names.lines()[1].decimal);
    CHECK_FALSE(names.lines()[2].decimal);
    CHECK(names.lines()[3].decimal);
    CHECK_FALSE(names.lines()[4].decimal);
    CHECK(describe(names)[4] == "number 3/7 ≈ 0.4285714286");

    // The result as a formula: √2 over 2, then ≈ and the decimal.
    const Line line = last_line({"sin(pi/4)"});
    REQUIRE(line.result.has_value());
    CHECK(latex(*line.result) == "\\frac{\\sqrt{2}}{2} \\approx 0.7071067812");
    CHECK(latex(*last_line({"1/4 - 5/2"}).result) == "-\\frac{9}{4} = -2.25");
    CHECK(latex(*last_line({"cos(pi/5)"}).result) ==
          "\\frac{1 + \\sqrt{5}}{4} \\approx 0.8090169944");
    CHECK(latex(*last_line({"tan(pi/8)"}).result) == "-1 + \\sqrt{2} \\approx 0.4142135624");
    CHECK(latex(*last_line({"pi*5/6"}).result) == "\\frac{5\\pi}{6} \\approx 2.617993878");
}

TEST_CASE("Exact: the coordinates of points on the graph") {
    using std::numbers::pi;
    // What a slider writes that goes in steps (step 22).
    CHECK(sheet::step_text(0, 0.1, 3, true) == "0.3");
    CHECK(sheet::step_text(-10, 0.5, 21, true) == "0.5");
    CHECK(sheet::step_text(-10, 0.5, 20, true) == "0");
    CHECK(sheet::step_text(0, 1, 7, false) == "7");
    CHECK(sheet::step_text(0, pi / 6, 3, false) == "pi/2");
    CHECK(sheet::step_text(-pi, pi / 6, 1, false) == "-5pi/6");
    CHECK(sheet::step_text(0, 1.0 / 3, 2, false) == "2/3");
    CHECK(sheet::step_text(0, 0.25, 1, false) == "1/4");  // of a step typed as 1/4
    CHECK(sheet::step_text(0, 0.25, 1, true) == "0.25");
    CHECK(sheet::step_text(0.5, pi / 6, 1, true) == "1.023598776");
    CHECK(sheet::step_text(0, 1e-7, 3, true) == "3e-07");
    CHECK(sheet::step_text(0, 1e20, 3, true) == "3e+20");
    // Each of them can be read, and is the number again.
    for (const double step : {0.1, 0.25, 1e-7, 1e20, 1.0 / 3, pi / 12}) {
        for (int k = -40; k <= 40; ++k) {
            const std::string text = sheet::step_text(0, step, k, step == 0.1);
            INFO(k << " steps of " << step << ": " << text);
            const std::optional<double> value = last_line({"a = " + text}).value;
            REQUIRE(value.has_value());
            CHECK(std::fabs(*value - k * step) <= 1e-9 * step);
        }
    }

    CHECK(sheet::exact_label(std::sqrt(3.0)) == "√3");
    CHECK(sheet::exact_label(1.0 / 3) == "1/3");
    CHECK(sheet::exact_label(4.0 / 27) == "4/27");
    CHECK(sheet::exact_label(-pi / 2) == "−π/2");
    CHECK(sheet::exact_label(-1 - std::sqrt(2.0)) == "−1 − √2");
    CHECK(sheet::exact_label(1.0 / 1024) == "1/1024");  // 0.0009765625 has 7 digits
    // Decimals of at most 6 digits are written as decimals.
    CHECK_FALSE(sheet::exact_label(1.5).has_value());
    CHECK_FALSE(sheet::exact_label(-2.25).has_value());
    CHECK_FALSE(sheet::exact_label(1.0 / 128).has_value());  // 0.0078125
    CHECK_FALSE(sheet::exact_label(2).has_value());
    CHECK_FALSE(sheet::exact_label(1.4999999999999998).has_value());  // 1.5 after rounding
    CHECK_FALSE(sheet::exact_label(std::numbers::e).has_value());
}

TEST_CASE("Equation: a polynomial has all its real solutions, exact where they can be") {
    struct Example {
        std::string_view text;
        std::string_view line;
    };
    const Example examples[] = {
        {"x^2 = 2", "equation x = -√2 ≈ -1.414213562; x = √2 ≈ 1.414213562"},
        {"2x^2 + 3x - 7 = 0",
         "equation x = (-3 - √65)/4 ≈ -2.765564437; x = (-3 + √65)/4 ≈ 1.265564437"},
        {"x^2 + x = 1", "equation x = (-1 - √5)/2 ≈ -1.618033989; x = (-1 + √5)/2 ≈ 0.6180339887"},
        {"x^2/4 + x/6 = 1/9",
         "equation x = (-1 - √5)/3 ≈ -1.078689326; x = (-1 + √5)/3 ≈ 0.4120226592"},
        {"3x^2 = 5", "equation x = -√15/3 ≈ -1.290994449; x = √15/3 ≈ 1.290994449"},
        {"2x + 1 = 0", "equation x = -1/2 = -0.5"},
        {"10^6 x^2 = 1", "equation x = -1/1000 = -0.001; x = 1/1000 = 0.001"},
        {"(x + 1/3)(x - 1/7) = 0", "equation x = -1/3 ≈ -0.3333333333; x = 1/7 ≈ 0.1428571429"},
        // Above degree 2: fractions exactly, and so a parabola that is left after them
        {"x^3 = 2x", "equation x = -√2 ≈ -1.414213562; x = 0; x = √2 ≈ 1.414213562"},
        {"2x^3 - x^2 = 0", "equation x = 0; x = 1/2 = 0.5"},
        {"x^4 - 5x^2 + 6 = 0",
         "equation x = -√3 ≈ -1.732050808; x = -√2 ≈ -1.414213562; x = √2 ≈ 1.414213562; "
         "x = √3 ≈ 1.732050808"},
        {"x^3 = 2", "equation x = 1.25992105"},
        {"x^5 - x - 1 = 0", "equation x = 1.167303978"},
        {"x^30 = 2", "equation x = -1.023373892; x = 1.023373892"},
        // A solution that is there twice is written once.
        {"x^2 - 2x + 1 = 0", "equation x = 1"},
        {"(x-1)^2 (x+2) = 0", "equation x = -2; x = 1"},
        {"(x^2-2)^2 = 0", "equation x = -√2 ≈ -1.414213562; x = √2 ≈ 1.414213562"},
        // No solution, or every x
        {"x^2 = -1", "equation No real solution; x = ±i"},
        {"x^4 + 1 = 0",
         "equation No real solution; x = √2/2 ± √2/2 i ≈ 0.7071067812 ± 0.7071067812i; "
         "x = -√2/2 ± √2/2 i ≈ -0.7071067812 ± 0.7071067812i"},
        {"x^2 = -1, x > 0", "equation No real solution"},
        {"x + 1 = x", "equation No solution"},
        {"2(x + 1) = 2x + 2", "equation Every x is a solution"},
        // With a decimal in the line, only decimals; π makes the numbers decimals too.
        {"x^2 = 0.5", "equation x = -0.7071067812; x = 0.7071067812"},
        {"0.5x = 1", "equation x = 2"},
        {"x^2 = pi", "equation x = -1.772453851; x = 1.772453851"},
        // Without the numbers that are too small or too large for a double, each x would be a
        // solution of the first one, and none of the second one.
        {"x*1e-200*1e-200 = 0",
         "wrong: The solutions of this equation cannot be calculated accurately"},
        {"x^2*1e200*1e200 + x = 1",
         "wrong: The solutions of this equation cannot be calculated accurately"},
        {"x*1e-320 = 1e-320", "equation x = 1"},
    };
    for (const Example& example : examples) {
        INFO("line: " << example.text);
        CHECK(describe(last_line({std::string(example.text)})) == example.line);
    }
    const Line line = last_line({"2x^2 + 3x - 7 = 0"});
    CHECK(line.unknown == "x");
    REQUIRE(line.solutions.size() == 2);
    CHECK_THAT(line.solutions[0].value, WithinRel((-3 - std::sqrt(65.0)) / 4, 1e-15));
    CHECK_THAT(line.solutions[1].value, WithinRel((-3 + std::sqrt(65.0)) / 4, 1e-15));
    CHECK(line.solutions[0].period == 0);
    REQUIRE(line.rows.size() == 2);
    CHECK(sheet::latex(line.rows[0].formula) ==
          "x = \\frac{-3 - \\sqrt{65}}{4} \\approx -2.765564437");
    CHECK(line.rows[0].copies == Texts{"(-3 - √65)/4", "-2.765564437"});
    // What a copy gives is read back as the same number.
    CHECK_THAT(last_line({line.rows[1].copies[0]}).value.value_or(0),
               WithinRel(line.solutions[1].value, 1e-15));
}

TEST_CASE("Equation: with sin, cos and tan of a x + b, the solutions in one period and k periods") {
    struct Example {
        std::string_view text;
        std::string_view line;
    };
    const Example examples[] = {
        {"sin(x) = 1/2", "equation x = π/6 + 2kπ; x = 5π/6 + 2kπ; k ∈ ℤ"},
        {"sin(x) = 0", "equation x = kπ; k ∈ ℤ"},
        {"cos(x) = 1", "equation x = 2kπ; k ∈ ℤ"},
        {"cos(x) = -1", "equation x = π + 2kπ; k ∈ ℤ"},
        {"tan(x) = 1", "equation x = π/4 + kπ; k ∈ ℤ"},
        {"sin(x) = cos(x)", "equation x = π/4 + kπ; k ∈ ℤ"},
        {"sin(x/2) = 1", "equation x = π + 4kπ; k ∈ ℤ"},
        {"tan(2x) = sqrt(3)", "equation x = π/6 + kπ/2; k ∈ ℤ"},
        {"sin(pi x) = 0", "equation x = k; k ∈ ℤ"},
        // Solutions at equal distances are one.
        {"2cos(x)^2 = cos(x) + 1", "equation x = 2kπ/3; k ∈ ℤ"},
        {"sin(2x) = sin(x)", "equation x = kπ; x = π/3 + 2kπ; x = 5π/3 + 2kπ; k ∈ ℤ"},
        {"sin(3x + 1) = 1/2", "equation x = 0.5393312927 + 2kπ/3; x = 1.935594694 + 2kπ/3; k ∈ ℤ"},
        {"sin(x)^2 + cos(x)^2 = 1", "equation Every x is a solution"},
        {"sin(x) = 2", "equation No solution"},
        // Where the sides only touch, or where halving x stops just short of 0
        {"1 - sin(x) = 0", "equation x = π/2 + 2kπ; k ∈ ℤ"},
        {"cos(x)^2 = 0", "equation x = π/2 + kπ; k ∈ ℤ"},
        {"sin(x)^2 = 0", "equation x = kπ; k ∈ ℤ"},
        {"(sin(x) - 1)^2 = 0", "equation x = π/2 + 2kπ; k ∈ ℤ"},
        {"sin(1000x) = 0", "equation x = kπ/1000; k ∈ ℤ"},
        // Where the sides are exactly equal for a stretch, here within 1.45 * 10^-4 of the
        // solution, as 1 + 10^-16 is 1 for a double: the middle of it.
        {"(sin(x) - 1)^2 + 1 = 1", "equation x = π/2 + 2kπ; k ∈ ℤ"},
        {"cos(x - 1)^4 + 1 = 1", "equation x = 2.570796327 + kπ; k ∈ ℤ"},
        // Solutions at almost equal distances are two.
        {"sin(x) = 10^-12", "equation x = 1e-12 + 2kπ; x = 3.141592654 + 2kπ; k ∈ ℤ"},
        // With a range, the solutions in it
        {"sin(x) = 1/2, 0 ≤ x ≤ 2pi", "equation x = π/6 ≈ 0.5235987756; x = 5π/6 ≈ 2.617993878"},
        {"sin(x) = 0, 0 <= x <= 2pi", "equation x = 0; x = π ≈ 3.141592654; x = 2π ≈ 6.283185307"},
        {"sin(x) = 0, 0 < x < 2pi", "equation x = π ≈ 3.141592654"},
        {"sin(x)=1/2,0<=x<=pi/2", "equation x = π/6 ≈ 0.5235987756"},  // not 2.0
        {"x^2=2,1/2<x", "equation x = √2 ≈ 1.414213562"},
        {"sin(x) = 0, -10 ≤ x ≤ 10",
         "equation x = -3π ≈ -9.424777961; x = -2π ≈ -6.283185307; x = -π ≈ -3.141592654; x = 0; "
         "x = π ≈ 3.141592654; x = 2π ≈ 6.283185307; x = 3π ≈ 9.424777961"},
        {"sin(x) = 0, 0 ≤ x ≤ 100",
         "equation x = 0; x = π ≈ 3.141592654; x = 2π ≈ 6.283185307; x = 3π ≈ 9.424777961; "
         "x = 4π ≈ 12.56637061; x = 5π ≈ 15.70796327; x = 6π ≈ 18.84955592; "
         "x = 7π ≈ 21.99114858; x = 8π ≈ 25.13274123; x = 9π ≈ 28.27433388; and 22 more"},
        {"sin(x) = 1/2, x > 0",
         "unfinished: There are too many solutions to list. Give the range two ends, as in "
         "0 ≤ x ≤ 10"},
        {"sin(x) = 0, 0 ≤ x ≤ 10000",
         "unfinished: There are too many solutions in this range to list. Make it smaller"},
    };
    for (const Example& example : examples) {
        INFO("line: " << example.text);
        CHECK(describe(last_line({std::string(example.text)})) == example.line);
    }
    const Line line = last_line({"sin(x) = 1/2"});
    REQUIRE(line.solutions.size() == 2);
    CHECK_THAT(line.solutions[1].value, WithinRel(5 * std::numbers::pi / 6, 1e-15));
    CHECK_THAT(line.solutions[1].period, WithinRel(2 * std::numbers::pi, 1e-15));
    REQUIRE(line.rows.size() == 3);
    CHECK(sheet::latex(line.rows[0].formula) == "x = \\frac{\\pi}{6} + 2k\\pi");
    CHECK(sheet::latex(line.rows[2].formula) == "k \\in \\mathbb{Z}");
    CHECK(sheet::latex(*last_line({"sin(x) = 1/2, 0 ≤ x ≤ 2pi"}).formula) ==
          "\\sin(x) = \\frac{1}{2}, 0 \\leq x \\leq 2\\pi");

    CHECK(describe(
              sheet_of({"sin(x) = 1/2", "tan(x) = 1", "cos(x) = -1/2, 0 ≤ x ≤ 360", "sin(x) = 0"},
                       expr::AngleMode::Degrees)) ==
          Texts{"equation x = 30 + 360k; x = 150 + 360k; k ∈ ℤ", "equation x = 45 + 180k; k ∈ ℤ",
                "equation x = 120; x = 240", "equation x = 180k; k ∈ ℤ"});
}

TEST_CASE("Equation: other equations are searched, farther than 1000 if need be") {
    struct Example {
        std::string_view text;
        std::string_view line;
    };
    const Example examples[] = {
        {"e^x = x + 2", "equation x = -1.84140566; x = 1.146193221"},
        {"sqrt(x + 5) = x - 1", "equation x = 4"},
        {"cos(x) = x", "equation x = 0.7390851332"},
        {"sin(x) = x", "equation x = 0"},  // where both sides are as flat as x^3
        {"2^x = 1024", "equation x = 10"},
        {"abs(x) = 3", "equation x = -3; x = 3"},
        {"sqrt(x) = 0", "equation x = 0"},  // where √x ends
        {"x^100 = 2", "equation x = -1.00695555; x = 1.00695555"},
        {"x^x = 10^100", "equation x = 56.96124843"},
        {"ln(x) = 20", "equation x = 485165195.4"},
        {"sqrt(x) = 2000", "equation x = 4000000"},
        {"1/x = 0", "equation No solution"},
        {"e^(-x) = 0", "equation No solution"},  // though e^(-x) is 0 for a double beyond 745
        {"sqrt(x) = -1", "equation No solution"},
        {"x/x = 1", "equation Every x is a solution"},
        // Where the sides only touch, or meet twice between two of the values looked at
        {"(e^x - 1)^2 = 0", "equation x = 0"},
        {"(e^x - 1)^2 + 10^-12 = 0", "equation No solution"},
        {"abs(x - 1.005) = 0.000001", "equation x = 1.004999; x = 1.005001"},
        // A pole at each kπ is no solution.
        {"x/sin(x) = 0", "equation No solution"},
        // 1 + 10^-12 is 1.0000000000010000889 as a double, which would give 1.000088901e-12.
        {"e^x = 1 + 10^-12", "equation x = 1e-12"},
        // tan(x) = x has a solution next to each pole, and 1/sin(x) = x/1000 has them beyond 1000;
        // sin(1/x) = 0 has more and more of them closer to 0.
        {"tan(x) = x",
         "unfinished: There are too many solutions to list. After a comma, add a range such as "
         "0 ≤ x ≤ 10"},
        {"tan(x) = x, 0 ≤ x ≤ 10", "equation x = 0; x = 4.493409458; x = 7.725251837"},
        {"1/sin(x) = x/1000",
         "unfinished: There are too many solutions to list. After a comma, add a range such as "
         "0 ≤ x ≤ 10"},
        {"sin(1/x) = 0",
         "unfinished: There are too many solutions to list. After a comma, add a range such as "
         "0 ≤ x ≤ 10"},
        {"abs(x) = x",
         "wrong: Some solutions are all the numbers along a piece of the x axis, which cannot be "
         "shown yet"},
        {"sin(x) + sqrt(-1) = 0", "wrong: A negative number has no real square root"},
    };
    for (const Example& example : examples) {
        INFO("line: " << example.text);
        CHECK(describe(last_line({std::string(example.text)})) == example.line);
    }
    // From 0 to 100, tan(x) = x has 32 solutions, the last one 0.02 before a pole.
    const Line line = last_line({"tan(x) = x, 0 ≤ x ≤ 100"});
    REQUIRE(line.solutions.size() == 32);
    CHECK_THAT(line.solutions.back().value, WithinRel(98.95006282433188, 1e-14));
    CHECK(line.rows.back().text == "and 22 more");
    // sin(1/x) = 0 at x = 1/(kπ): from 0.01 to 1, for k from 1 to 31
    const Line near_0 = last_line({"sin(1/x) = 0, 0.01 ≤ x ≤ 1"});
    REQUIRE(near_0.solutions.size() == 31);
    CHECK_THAT(near_0.solutions.front().value, WithinRel(1 / (31 * std::numbers::pi), 1e-14));
    CHECK_THAT(near_0.solutions.back().value, WithinRel(1 / std::numbers::pi, 1e-14));
    CHECK_THAT(last_line({"ln(x) = 20"}).solutions.at(0).value,
               WithinRel(std::exp(20.0), 1e-14));  // ln is flat there: x is known to 4e-15
}

// The searches look at values 0.01 or more apart. These solutions are closer than that to 0, a pole
// or the end of a curve, or farther than 1000 from 0 (zeros_beside.cpp). The digits were calculated
// with 60 digits, apart from this program.
TEST_CASE("Equation: solutions next to 0, to a pole or to an end, and far away") {
    struct Example {
        std::string_view text;
        std::string_view line;
    };
    const Example examples[] = {
        {"ln(x) = -10", "equation x = 4.539992976e-5"},
        {"log(x) = -1", "equation x = 1/10 = 0.1"},
        {"1/x = 1000", "equation x = 1/1000 = 0.001"},
        {"1/x^2 = 10^6", "equation x = -1/1000 = -0.001; x = 1/1000 = 0.001"},
        {"x^(1/3) = -0.01", "equation x = -1e-6"},
        {"x^2/(0.01 - x) = 10^-7", "equation x = -3.167281613e-5; x = 3.157281613e-5"},
        {"e^x - x - 1 = 10^-20", "equation x = -1.414213562e-10; x = 1.414213562e-10"},
        {"acos(x^x) = 0.001", "equation x = 2.879687332e-8; x = 0.9999995"},
        {"ln((x/100)/(x x)) = 4", "equation x = 0.0001831563889"},
        {"sin(0.003/x) = 2 - 50x", "equation x = 0.03844073988"},
        {"e^(-1/x) = 10^-20", "equation x = 0.0217147241"},
        {"sqrt(x - x) = x + 0.003", "equation x = -0.003"},
        // A pole at 500, and the end of ln(x - 500)
        {"1/(x - 500) = 1000", "equation x = 500001/1000 = 500.001"},
        {"ln(x - 500) = -10", "equation x = 500.0000454"},
        {"tan(x) = 1000", "equation x = 1.569796327 + kπ; k ∈ ℤ"},
        // The solution is 5 + 10^-43: as a double, and with 10 digits, that is 5.
        {"ln(x - 5) = -100", "equation x = 5"},
        // Each of these has two solutions in one step of the searches, or one beside an end.
        {"sqrt(x) = 2x", "equation x = 0; x = 1/4 = 0.25"},
        {"(0.5 + x) sqrt(x) = sqrt(x)", "equation x = 0; x = 0.5"},
        {"sqrt(cos(5 - x)) = x^2", "equation x = -0.989088825; x = 0.2813454253"},
        {"sqrt(cos(0.5 + x)) = 250 - x", "equation x = 249.5045852"},
        // Farther than 1000 from 0. The half-life of carbon-14 is 5730 years.
        {"0.5^(x/5730) = 10^-20", "equation x = 380692.9597"},
        {"sin(x/1000) = x/10000",
         "equation x = -8423.203932; x = -7068.174358; x = -2852.341894; x = 0; x = 2852.341894; "
         "x = 7068.174358; x = 8423.203932"},
        {"sqrt(x^2 + 1) - x = 10^-9", "equation x = 500000000"},
        {"sqrt(x + 800) - sqrt(x) = 10", "equation x = 1225"},
        {"4.3 ln(-0.009x - 8.6) = -0.67", "equation x = -1050.635375"},
        {"asin(5/x) = 10^-7", "equation x = 50000000"},
        {"x - sqrt(x^2 - 1) = 10^-7", "equation x = 5000000"},
        {"x + sin(x) = 10^30", "equation x = 1e30"},
        // Next to 0: 1 - (1 - 10^-20) is 10^-20, and so is what √2² - 2 is not.
        {"1/x^2 = 10^20", "equation x = -1e-10; x = 1e-10"},
        {"x + sin(x) = 1 - (1 - 10^-20)", "equation x = 5e-21"},
        {"x^3 + sin(x) = sqrt(2)^2 - 2", "equation x = 0"},
        {"sin(x) + x = 1/3 + 1/3 + 1/3 - 1", "equation x = 0"},
        // The exponent is 0 at 2.5·10^9, though not with the double next to 0.00028.
        {"e^(700000x - 0.00028x^2) = 9.18*10^34", "equation x = 0.0001150070291; x = 2500000000"},
        // Right next to a place, 12.5
        {"e^(0.003^3 - (x - 12.5)) = 1", "equation x = 12.50000003"},
        {"(e^(0.003^3 - (x - 12.5)) - 1)^2 = 0", "equation x = 12.50000003"},
        // Where x/x can become more than 1, for the rounding of a double
        {"sqrt(ln(x/x)) = 0.02 - x", "equation x = 0.02"},
        {"asin(ln(x))^(acos(x/x)) = |x|", "equation x = 1"},
        {"(-1)^(acos(x/x)) = x + 2", "equation x = -1"},
        // Where the sides only touch
        {"(1/x - 1000)^2 = 0", "equation x = 1/1000 = 0.001"},
        {"(1/x - 1000)^4 = 0", "equation x = 1/1000 = 0.001"},
        {"(1/x - 1000)^10 = 0", "equation x = 1/1000 = 0.001"},
        {"x e^(-x/5000) = 5000/e", "equation x = 5000"},
        {"ln(x) (40 - ln(x)) = 400", "equation x = 485165195.4"},
        {"ln(x) (80 - ln(x)) = 1600", "equation x = 2.353852668e17"},
        // A side too large for a double, at 900 and at -900; and one that divides by such a number,
        // at -1024 and at 308.25
        {"4 e^x = 50 e^(-0.8x)", "equation x = 1.40318258"},
        {"(x^2 + 1)/2^(-x) = 5*2^x", "equation x = -2; x = 2"},
        {"x^4/10^x = 16*10^(-x)", "equation x = -2; x = 2"},
        {"(x + 250)^2/e^(7 - x) = e^x", "equation x = -283.115452; x = -216.884548"},
        {"e^(|x|/sin(x)) = 0.1", "equation x = -2.046709589"},
    };
    for (const Example& example : examples) {
        INFO("line: " << example.text);
        CHECK(describe(last_line({std::string(example.text)})) == example.line);
    }
    CHECK(describe(sheet_of({"tan(x) = 1000", "1/tan(x) = 1000", "asin(5/x) = 10^-4",
                             "((x^(5/4))^(-3))^(atan(x) - 12.5^(-2)) = 0.003",
                             "(ln(x/x))^(atan(250 - x)) = 2 + x"},
                            expr::AngleMode::Degrees)) ==
          Texts{"equation x = 89.94270424 + 180k; k ∈ ℤ",
                "equation x = 0.05729576041 + 180k; k ∈ ℤ", "equation x = 2864788.976",
                "equation x = 1.034280703", "equation x = -2"});
}

// The searches must come close enough to all of them, also in a range that is very wide.
TEST_CASE("Equation: all the solutions in a range") {
    const auto solutions = [](std::string_view text) {
        const Line line = last_line({std::string(text)});
        INFO("line: " << text << ", " << describe(line));
        REQUIRE_FALSE(line.solutions.empty());
        std::vector<double> xs;
        for (const calc::sheet::Solution& solution : line.solutions) xs.push_back(solution.value);
        return xs;
    };
    // √((k + 1/2)π) and the cube root of that, where the sine only touches 1 or -1
    const auto number = [](std::size_t k) { return static_cast<double>(k); };
    std::vector<double> xs = solutions("sin(x^2)^2 = 1, 0 ≤ x ≤ 5");
    REQUIRE(xs.size() == 8);
    for (std::size_t k = 0; k < xs.size(); ++k) {
        CHECK_THAT(xs[k], WithinRel(std::sqrt((number(k) + 0.5) * std::numbers::pi), 1e-12));
    }
    xs = solutions("sin(x^3)^2 = 1, 0 ≤ x ≤ 5");
    REQUIRE(xs.size() == 40);
    for (std::size_t k = 0; k < xs.size(); ++k) {
        CHECK_THAT(xs[k], WithinRel(std::cbrt((number(k) + 0.5) * std::numbers::pi), 1e-12));
    }
    // e^(kπ/5), for k from -10 to 4: more and more of them next to 0
    xs = solutions("|cos(5ln(x))| = 1, 0.001 ≤ x ≤ 15.5");
    REQUIRE(xs.size() == 15);
    for (std::size_t k = 0; k < xs.size(); ++k) {
        CHECK_THAT(xs[k], WithinRel(std::exp((number(k) - 10) * std::numbers::pi / 5), 1e-12));
    }
    // The tangent of a tangent is never more than 75, so there are none beyond 77.
    xs = solutions("tan(tan(cos(x))) = 2 - x, 0 ≤ x ≤ 10^6");
    REQUIRE(xs.size() == 24);
    CHECK_THAT(xs[0], WithinRel(0.7522706325771999, 1e-12));
    CHECK_THAT(xs[19], WithinRel(59.73820447998039, 1e-12));
    CHECK(describe(sheet_of({"e^(tan(x)) - sqrt(e^x) = 0.003^3, -27000 ≤ x ≤ -26000"},
                            expr::AngleMode::Degrees)) ==
          Texts{"equation x = -26906.71592; x = -26726.71592; x = -26546.71592; "
                "x = -26366.71592; x = -26186.71592; x = -26006.71592"});
}

TEST_CASE("Equation: x in a unit of any size") {
    // The solutions for 10^9 x are those for x, divided by 10^9: light has about 10^15 periods in
    // a second. Without a range, sin(10^9 x) = 0.5 had too many, and sin(10^18 x) = 0.5 only one.
    const auto with = [](std::string text, const std::string& x) {
        for (std::size_t i = 0; (i = text.find('X', i)) != std::string::npos; i += x.size()) {
            text.replace(i, 1, x);
        }
        return text;
    };
    struct Example {
        std::string equation;
        bool has_range = false;
    };
    const Example examples[] = {
        {"sin(X) = 0.5"},       {"cos(X) = 1"},         {"tan(X) = 1"},
        {"sin(X)^2 = 1/4"},     {"sin(2X) = sin(X)"},   {"sin(X) = 0.99999999"},
        {"sin(X) = 2"},         {"sin(X) = X/5"},       {"e^(-X) = 0.5"},
        {"sin(X) = 0.5", true}, {"sin(X) = X/5", true}, {"sin(X^2) = 0.5", true},
        {"X^3 - X = 0.1"},
    };
    for (const auto& [equation, has_range] : examples) {
        const Line line = last_line({with(equation, "(x)") + (has_range ? ", 0 ≤ x ≤ 12.3" : "")});
        REQUIRE(!line.rows.empty());
        for (const int power : {-300, -20, -9, -3, 3, 6, 7, 8, 9, 12, 15, 17, 18, 30, 100, 300}) {
            if (equation.contains("X^3") && std::abs(power) > 100) continue;  // 10^900
            const std::string factor = "10^" + std::to_string(power);
            const std::string text = with(equation, "(" + factor + " x)") +
                                     (has_range ? ", 0 ≤ x ≤ 12.3/" + factor : "");
            INFO("line: " << text);
            const Line found = last_line({text});
            CHECK(found.rows.size() == line.rows.size());
            REQUIRE(found.solutions.size() == line.solutions.size());
            const double k = std::pow(10, power);
            for (std::size_t i = 0; i < line.solutions.size(); ++i) {
                const sheet::Solution& expected = line.solutions[i];
                CHECK_THAT(found.solutions[i].value * k, WithinRel(expected.value, 1e-12));
                CHECK_THAT(found.solutions[i].period * k, WithinRel(expected.period, 1e-12));
            }
        }
    }
    CHECK(last_line({"sin(10^306 x) = 1/2"}).solutions.size() == 2);  // once, this did not end
    // Sides of any size: the square of 10^-200 is 0.
    for (const int power : {-300, -200, -100, 100, 200, 300}) {
        const std::string factor = "10^" + std::to_string(power);
        INFO("factor: " << factor);
        CHECK(describe(last_line({factor + " (x^2) = " + factor + " (2)"})) ==
              "equation x = -√2 ≈ -1.414213562; x = √2 ≈ 1.414213562");
        CHECK(last_line({factor + " (x^3 - x) = " + factor + " (0.1)"}).solutions.size() == 3);
    }
}

TEST_CASE("Equation: the solution 0, and the ends of a range") {
    struct Example {
        std::string_view text;
        std::string_view line;
    };
    const Example examples[] = {
        // Once, 0 was 5 × 10^-324 here, and with some ranges it was missing.
        {"3x^5 = 0.425x^2", "equation x = 0; x = 0.5213018007"},
        {"0.001x^4 = 0.001x, 0 ≤ x ≤ 10", "equation x = 0; x = 1"},
        {"-1.4x^5 = 6x^2, 0 ≤ x ≤ 10", "equation x = 0"},
        {"-1.4x^5 = 6x^2, 0 < x ≤ 10", "equation No solution"},
        // 2π is an end of the range, but for rounding.
        {"sin(x) = 0, 0 ≤ x ≤ 2pi", "equation x = 0; x = π ≈ 3.141592654; x = 2π ≈ 6.283185307"},
        {"sin(x) = 0, 0 < x < 2pi", "equation x = π ≈ 3.141592654"},
        {"sin(x + pi) = 0, 0 ≤ x ≤ 1", "equation x = 0"},
        {"sin(x + pi) = 0, 0 < x ≤ 1", "equation No solution"},
        // The end is close to 0, but it is not 0.
        {"sin(x) = 0, 0 ≤ x ≤ 10^-20", "equation x = 0"},
        {"sin(x) = 0, 10^-20 ≤ x ≤ 1", "equation No solution"},
        {"sin(10^-20 x) = 0, 0 ≤ x ≤ 10", "equation x = 0"},
        {"cos(10^9 x) = 1, 0 ≤ x ≤ 10^-25", "equation x = 0"},
    };
    for (const Example& example : examples) {
        INFO("line: " << example.text);
        CHECK(describe(last_line({std::string(example.text)})) == example.line);
    }
    const Line line = last_line({"sin(x) = 10^-13, 0 ≤ x ≤ 3"});
    REQUIRE(line.solutions.size() == 1);
    CHECK_THAT(line.solutions[0].value, WithinRel(1e-13, 1e-12));
}

TEST_CASE("Equation: what is only rounding is no solution, and an endless list is not begun") {
    // Beside a hole, where the left side comes as close to the right one as one likes but has no
    // value; and where a side is only 0 or 1 because a double cannot hold the difference, or the
    // powers of e are too small for one
    for (const std::string_view none :
         {"(x^2 - 1)/(x - 1) = 2", "(x^2 - 96^2)/(x - 96) = 192", "sin(x)/x = 1", "1 - e^(-x) = 1",
          "e^(-1/x) = 0", "e^(-1000 - x^2) = 0", "e^(-x)/e^(-x - 1) = 1", "e^(-1/x^2) + 1 = 1",
          "cos(5/x) + 1.5 + x - e^x = 4", "cos(e^100 - 250/x) = 1.5",
          // The sides come closer and closer to each other far away.
          "ln(1 + e^x) = x", "2^x + 1 = 2^x", "(2^x + 1)/2^x = 1", "atan(x) = pi/2",
          "sqrt(x^2 + x) = x + 1/2", "sqrt(x^2 + 1) = x",
          // Again and again, but they never meet.
          "cos(x) = 1 + 1/x^2", "sin(x) = 1 + 1/x^2", "cos(x) = 1 + 1/x^4",
          "e^(sin(x)) = e + 1/x^2"}) {
        INFO("line: " << none);
        CHECK(describe(last_line({std::string(none)})) == "equation No solution");
    }
    CHECK(describe(last_line({"e^x = x^x"})) == "equation x = 0; x = 2.718281828");
    CHECK(describe(last_line({"e^x + x = e^x"})) == "equation x = 0");
    // Of these solutions, 13.81551006 and (k + 1/2)π, only 5 to 8 digits are known. What is shown
    // is a decimal and no fraction, though 13.81551 is one.
    const Line line = last_line({"ln(1 + e^x) = x + 10^-6"});
    REQUIRE(line.solutions.size() == 1);
    CHECK_THAT(line.solutions[0].value, WithinRel(13.815510057964, 1e-6));
    CHECK(line.solutions[0].is_rounded);
    CHECK(describe(line).find('/') == std::string::npos);
    const Line waves = last_line({"ln(cos(x) + e^x) = x, 14 ≤ x ≤ 21"});
    REQUIRE(waves.solutions.size() == 3);
    for (std::size_t k = 0; k < 3; ++k) {
        CHECK_THAT(waves.solutions[k].value,
                   WithinRel((static_cast<double>(k) + 4.5) * std::numbers::pi, 1e-4));
    }
    CHECK(describe(last_line({"(x^2 - 1)/(x - 1) = 2.001"})) == "equation x = 1.001");
    CHECK(describe(last_line({"(x^2 - 96^2)/(x - 96) = -0.71"})) == "equation x = -96.71");
    for (const std::string_view endless : {"x sin(x) = 5000",
                                           "x sin(100 pi x) = 0",
                                           "ln(x sin(x)) = 12",
                                           "ln(sin(x)) = x - 200",
                                           "ln(sin(x))^2 = 2x",
                                           "sqrt(sin(4/x)) = x^2",
                                           "cos(ln(x + 4)) = e^x",
                                           "x/100 + 20 - cos(1.5x) = 250",
                                           "ln(|x| cos(x)) = 7",
                                           "sqrt(x sin(x)) = 1000",
                                           "x + sin(x^2) = 10^6",
                                           "x sin(x^3) = 5000",
                                           "x + 50 sin(x^3) = 3000",
                                           "cos(x)/cos(x^2) = 0",
                                           "sin(x)/sin(x^2) = 0",
                                           "tan(log(x)) + 1/sqrt(x) = 1.5 - x",
                                           "3^(tan(x)) = x^100",
                                           "cos(x^(-4)) = 1",
                                           "cos(x^100) = 1",
                                           "ln(cos(x) + e^x) = x",
                                           "asin(0.003^x tan(x)) = sin(4)"}) {
        INFO("line: " << endless);
        CHECK(describe(last_line({std::string(endless)})) ==
              "unfinished: There are too many solutions to list. After a comma, add a range such "
              "as 0 ≤ x ≤ 10");
    }
    // In degrees; ln(cbrt(cos(x))) is never more than 0.
    const Texts degrees =
        describe(sheet_of({"1/(1 - cos(0.003/x)) = 1/x", "ln(cbrt(cos(x))) = x^(-2)",
                           "cos(x) = 1 + 1/x^2", "sin(x) = 1 + 1/x^2"},
                          expr::AngleMode::Degrees));
    CHECK(degrees[0].starts_with("unfinished: There are too many solutions to list."));
    for (std::size_t i = 1; i < degrees.size(); ++i) CHECK(degrees[i] == "equation No solution");
}

// sin(…) and cos(…) lie between -1 and 1, however fast they go up and down (bounds.cpp).
TEST_CASE("Equation: curves that go up and down faster and faster") {
    struct Example {
        std::string_view text;
        std::string_view line;
    };
    const Example examples[] = {
        {"sin(x^2) = 10", "equation No solution"},
        {"sin(x^3) = 100", "equation No solution"},
        {"sin(e^x) = 3", "equation No solution"},
        {"sin(1/x) = 10", "equation No solution"},
        {"tan(1/x) = 1/x, x > 1", "equation No solution"},
        {"sin(x)^2 = -1/x^4", "equation No solution"},
        {"sin(x^2) = x", "equation x = 0"},
        {"cos(x^2) = 2x", "equation x = 0.4861055725"},
        {"cos(x^2) = x/3",
         "equation x = -1.996097497; x = -1.439140143; x = 1.094269232; x = 2.371500399; "
         "x = 2.607739533"},
        {"cos(e^x) = x + x", "equation x = 0.1815885638"},
        {"7x/sin(e^x) = 12.5", "equation x = 0.9484351069"},
        {"|e^x cos(x)| = 2 - 3", "equation No solution"},
        {"(sin(e^x))^(-3) = 0.02", "equation No solution"},
        {"1/sin(x^3) = 0.5", "equation No solution"},
        {"x^3 + sin(x^3) = 500", "equation x = 7.942272677"},
        {"(x - 8)(x - 15)(x - 40)/cos(x^2) = 0", "equation x = 8; x = 15; x = 40"},
        {"cos(x^2) = 100(x - 50)", "equation x = 50.00966649"},
        {"(x - 0.5) abs(e^x) = 0", "equation x = 0.5"},
        {"abs(e^x) (x^2 - 3) = 0", "equation x = -√3 ≈ -1.732050808; x = √3 ≈ 1.732050808"},
        // Three solutions very close to 0, or very far away, are not the first of endlessly many.
        {"1/((ln(x) + 15)(ln(x) + 14)(ln(x) + 13)) = 10^9",
         "equation x = 3.059023207e-7; x = 8.315287183e-7; x = 2.260329408e-6"},
        {"1/(x - 10^10) + 1/(x - 2*10^10) + 1/(x - 3*10^10) = 1",
         "equation x = 1e10; x = 2e10; x = 3e10"},
    };
    for (const Example& example : examples) {
        INFO("line: " << example.text);
        CHECK(describe(last_line({std::string(example.text)})) == example.line);
    }
    const std::string_view too_many =
        "unfinished: There are too many solutions to list. After a comma, add a range such as "
        "0 ≤ x ≤ 10";
    for (const std::string_view endless :
         {"sin(x^2) = 0.5", "1/sin(ln(x)) = x", "7/x/sin(ln(x)) = 7", "tan(1/x) = 1/x",
          "tan(1/(x - 2)) = 1/(x - 2)^2", "0.707x^2 + tan(x^(1/4)) = 1.5",
          "sqrt(cos(x)) tan(sqrt(x)) = 12.5", "e^(x^2) sin(x) = 1"}) {
        INFO("line: " << endless);
        CHECK(describe(last_line({std::string(endless)})) == too_many);
    }
    for (const std::string_view endless :
         {"tan(1/x) = 1/x", "ln(5)/cos(0.1x) = x - 5", "tan(sqrt(x)) = x"}) {
        INFO("line in degrees: " << endless);
        CHECK(describe(sheet_of({std::string(endless)}, expr::AngleMode::Degrees)) ==
              Texts{std::string(too_many)});
    }
    // Looked for beyond 1000 as long as there are more
    const Line line = last_line({"5000 cos(sqrt(x)) = x"});
    REQUIRE(line.solutions.size() == 23);
    CHECK_THAT(line.solutions.front().value, WithinRel(2.465852002919157, 1e-14));
    CHECK_THAT(line.solutions.back().value, WithinRel(4814.712184737168, 1e-13));
    CHECK(last_line({"(250 + x)/sin(x) = 100, -1000 ≤ x ≤ 1000"}).solutions.size() == 63);
}

// The sides differ by less than 16 digits show in a whole piece around these solutions: those of
// the first one by x^5/120. Only one of the x there is a solution, and it is known to the last
// digit.
TEST_CASE("Equation: a solution where the sides are almost equal around it") {
    struct Example {
        std::string_view text;
        std::string_view line;
    };
    const Example examples[] = {
        {"sin(x) = x - x^3/6", "equation x = 0"},
        {"cos(x) = 1 - x^2/2 + x^4/24", "equation x = 0"},
        {"e^x = 1 + x + x^2/2 + x^3/6", "equation x = 0"},
        {"e^x + e^(-x) = 2 + x^2", "equation x = 0"},
        {"ln(x) = (x - 1) - (x - 1)^2/2", "equation x = 1"},
        {"1/x = 1 - (x - 1) + (x - 1)^2", "equation x = 1"},
        {"sqrt(x) + 1/sqrt(x) = 2", "equation x = 1"},
        {"x + 1/x = 2 + (x - 1)^2", "equation x = 1"},
        {"e^x = e x", "equation x = 1"},
        {"x^e = e^x", "equation x = 2.718281828"},
        {"cos(x - 0.3) = 1 - (x - 0.3)^2/2, 0 <= x <= 1", "equation x = 0.3"},
        {"sin(x) = 1 - (x - pi/2)^2/2", "equation x = π/2 ≈ 1.570796327"},
        {"3 sin(x) = sin(3x), 1 <= x <= 7", "equation x = π ≈ 3.141592654; x = 2π ≈ 6.283185307"},
        {"ln(x - 2)^3 - 15 ln(x - 2)^2 + 75 ln(x - 2) = 125", "equation x = 150.4131591"},
        // The first terms of the Taylor series of a function, next to a decimal
        {"sqrt(x) = sqrt(7.75)(1 + (x/7.75 - 1)/2 - (x/7.75 - 1)^2/8 + (x/7.75 - 1)^3/16)",
         "equation x = 7.75"},
        {"ln(x) = ln(88.6) + (x/88.6 - 1) - (x/88.6 - 1)^2/2 + (x/88.6 - 1)^3/3 - "
         "(x/88.6 - 1)^4/4",
         "equation x = 88.6"},
        // The first of these touch, the others cross.
        {"cos(x) (e^x + e^(-x))/2 = 1, 0 <= x <= 20",
         "equation x = 0; x = 4.730040745; x = 7.853204624; x = 10.99560784; x = 14.13716549; "
         "x = 17.27875966"},
    };
    for (const Example& example : examples) {
        INFO("line: " << example.text);
        CHECK(describe(last_line({std::string(example.text)})) == example.line);
    }
    // Next to a hole, the sides are as close as one likes too. But there is no solution.
    for (const std::string_view none :
         {"ln(x)/(x - 1) = 1", "sin(x - 1)/(x - 1) = 1", "(1 - cos(x))/x^2 = 1/2",
          "(e^x - 1 - x - x^2/2 - x^3/6)/x^4 = 1/24", "ln(cbrt(cos(x))) = x^(-4)"}) {
        INFO("line: " << none);
        CHECK(describe(last_line({std::string(none)})) == "equation No solution");
    }
}

TEST_CASE("Equation: powers and angles far from any special x, or too large for a double") {
    struct Example {
        std::string_view text;
        std::string_view line;
    };
    const Example examples[] = {
        {"x^(-2) = 100", "equation x = -1/10 = -0.1; x = 1/10 = 0.1"},
        {"log(sqrt(x^(-2))) = 1, 0 <= x <= 10^6", "equation x = 1/10 = 0.1"},
        {"asin(x/x) = 100x", "equation x = π/200 ≈ 0.01570796327"},
        {"atan(ln(4)^(x - 250)) = e^x", "equation x = -121.26926"},
        {"250^(10^x + tan(x)) = 2x, 0 <= x <= 7", "equation x = 1.596262466; x = 4.712408371"},
        {"e^(-x) (x - 700) = 0", "equation x = 700"},
        {"x^x = x", "equation x = -1; x = 1"},
        {"(x - 10)/x^x = 10, -100 <= x <= 0", "equation No solution"},
        // Negative numbers to a power that is whole
        {"(250 + x)^(1.5/0.003) = 5", "equation x = -251.0032241; x = -248.9967759"},
        {"(x - 3)^log(100) = e^x", "equation x = 1.188409917"},
    };
    for (const Example& example : examples) {
        INFO("line: " << example.text);
        CHECK(describe(last_line({std::string(example.text)})) == example.line);
    }
    // The last one was once an endless loop: next to 0, this power of -sin(x) is 0 for every x that
    // a double can hold.
    CHECK(describe(sheet_of({"asin(x/x)/(12.5x + 0.5^x) = 1.5", "acos(12.5^(3/5) sin(x)) = x/2",
                             "sin(x) = e^x, -1000 ≤ x ≤ 0", "e^(2x) = tan(x), -400 ≤ x ≤ 0",
                             "acos(x/x) = x", "((x - x) - sin(x))^sqrt(12.5x) = x^3"},
                            expr::AngleMode::Degrees)) ==
          Texts{"equation x = -7.232750776; x = 4.797122521",
                "equation x = 12.6140356; x = 180; x = 347.3859644",
                "equation x = -900; x = -720; x = -540; x = -360; x = -180",
                "equation x = -360; x = -180", "equation No solution", "equation No solution"});
}

// Values at equal distances cannot tell: from -10 to 10, √(x - 10) = 0 has only one, at 10.
TEST_CASE("Equation: the sides are equal for every x, along a piece, or only at some x") {
    for (const std::string_view every :
         {"sin(x) = cos(x - pi/2)", "ln(e^x) = x", "e^(x + 1) = e e^x", "asin(x) + acos(x) = pi/2",
          "ln(x^2) = 2 ln(|x|)", "x^x = e^(x ln(x))", "x^(1/3) = cbrt(x)",
          "0.1 e^x + 0.2 e^x = 0.3 e^x", "(e^x + e^(-x))^2 - (e^x - e^(-x))^2 = 4",
          "ln(x) + ln(1/x) = 0", "ln(x^2 + 1) - ln(x^2) = ln(1 + 1/x^2)", "sqrt(x - 50)^2 = x - 50",
          "sqrt(x - 5000)^2 = x - 5000", "sqrt(x^2) = x, x > 0", "|x| = x, 0 <= x <= 5",
          "|x^2 - 4| = 4 - x^2, 0 <= x <= 2"}) {
        INFO("line: " << every);
        CHECK(describe(last_line({std::string(every)})) == "equation Every x is a solution");
    }
    for (const std::string_view along :
         {"|x| = x", "|x|/x = 1", "|x - 20| = 20 - x", "|x - 2000| = 2000 - x",
          "|x - 1| + |x - 2| = 1", "|x - 0.5| + |x - 0.75| = 0.25", "|x - 300| + |x - 301| = 1",
          "|x| = x, x >= -0.001", "|ln(x)| = ln(x)", "asin(sin(x)) = x"}) {
        INFO("line: " << along);
        CHECK(describe(last_line({std::string(along)})) ==
              "wrong: Some solutions are all the numbers along a piece of the x axis, which cannot "
              "be shown yet");
    }
    struct Example {
        std::string_view text;
        std::string_view line;
    };
    const Example examples[] = {
        {"sqrt(x - 10) = 0", "equation x = 10"},
        {"sqrt(x - 10) = x - 10", "equation x = 10; x = 11"},
        {"sqrt(x - 10) (x - 12) = 0", "equation x = 10; x = 12"},
        {"sqrt(-10 - x) = x + 10", "equation x = -10"},
        {"sqrt(1 - x^2) = 1, 0 <= x <= 5000", "equation x = 0"},
        {"sqrt(x - 10) + sqrt(10 - x) = 0", "equation x = 10"},
        {"1 + 10^-12 sin(x) = 1", "equation x = kπ; k ∈ ℤ"},
        {"|x| + x = 10^-12", "equation x = 5e-13"},
        {"(e^x - 1)^20 + 1 = 1", "equation x = 0"},
        {"x sin(100 pi x) = 0, 0 <= x <= 0.05",
         "equation x = 0; x = 0.01; x = 0.02; x = 0.03; x = 0.04; x = 0.05"},
        // Not along a piece, but at each 3π/2 + 2kπ. 30 digits cannot tell the sides apart from
        // 86.39379797 to 86.39379798, one of the many places close to it.
        {"cos(sin(x) + x/x) = 1",
         "unfinished: There are too many solutions to list. After a comma, add a range such as "
         "0 ≤ x ≤ 10"},
    };
    for (const Example& example : examples) {
        INFO("line: " << example.text);
        CHECK(describe(last_line({std::string(example.text)})) == example.line);
    }
    // 1 to a power of 10^16 or more could be anything, as far as 30 digits can tell.
    CHECK(describe(sheet_of({"(atan(x)/atan(x))^(tan(x)^(-4)) = e^x, 0 <= x <= 0.01"},
                            expr::AngleMode::Degrees)) == Texts{"equation No solution"});
}

// Multiplied out, (x + 3000)^5 has terms up to 10^18 that cancel: 16 digits are not enough for its
// zeros, and for those of (x - 20)^20 not even 30 are.
TEST_CASE("Equation: a polynomial whose terms cancel") {
    struct Example {
        std::string_view text;
        std::string_view line;
    };
    const Example examples[] = {
        {"(x + 3000)^5 = 7", "equation x = -2998.524227"},
        {"(x + 100000)^3 = 3", "equation x = -99998.55775"},
        {"(250^3 + 0.5x)^3 = 2", "equation x = -31249997.48"},
        {"(x + 7)^11 = 1", "equation x = -6"},
        {"(x - 20)^20 = 3", "equation x = 18.94353269; x = 21.05646731"},
        {"(x - 1)(x - 1.000001) = 0", "equation x = 1; x = 1.000001"},
        {"x^3 - 10^-26 x = 0", "equation x = -1e-13; x = 0; x = 1e-13"},
        {"(12.5 + x)^3 = e^250", "equation x = 1.553126484e36"},
        // Of a degree above 30, it is searched like other equations.
        {"1000(1 + x/12)^360 = 5000", "equation x = -24.05376803; x = 0.05376803017"},
    };
    for (const Example& example : examples) {
        INFO("line: " << example.text);
        CHECK(describe(last_line({std::string(example.text)})) == example.line);
    }
    std::string product;
    for (int i = 1; i <= 15; ++i) product += "(x - " + std::to_string(i) + ")";
    const Line line = last_line({product + " = 0"});
    REQUIRE(line.solutions.size() == 15);
    for (int i = 1; i <= 15; ++i) {
        CHECK(line.solutions[static_cast<std::size_t>(i - 1)].value == i);
    }
}

TEST_CASE("Equation: the unknown, the other lines, and a range") {
    // The unknown is x, or the one name without a value. A second f(x) = … is an equation.
    CHECK(describe(sheet_of(
              {"f(x) = x^2 - 3x", "f(x) = 2", "f(t) = 2", "f'(x) = 0", "f(2) = -2", "f(2) = 2"})) ==
          Texts{"function",
                "equation x = (3 - √17)/2 ≈ -0.5615528128; x = (3 + √17)/2 ≈ 3.561552813",
                "equation t = (3 - √17)/2 ≈ -0.5615528128; t = (3 + √17)/2 ≈ 3.561552813",
                "equation x = 3/2 = 1.5", "equation true", "equation false: -2 ≠ 2"});
    CHECK(describe(sheet_of({"2r + 3 = 11", "s(t) = 4.9t^2", "s(t) = 20"})) ==
          Texts{"equation r = 4", "function", "equation t = -2.020305089; t = 2.020305089"});
    CHECK(last_line({"2r + 3 = 11"}).unknown == "r");
    CHECK(last_line({"2^10 = 1024"}).unknown.empty());
    const Line two = last_line({"a r = b"});
    CHECK(describe(two) == "unfinished: a, r and b are not defined");
    CHECK(two.missing == Texts{"a", "r", "b"});

    // A slider changes the solutions.
    CHECK(describe(sheet_of({"a = 2", "x^2 = a"})).back() ==
          "equation x = -√2 ≈ -1.414213562; x = √2 ≈ 1.414213562");
    CHECK(describe(sheet_of({"a = 2.5", "x^2 = a"})).back() ==
          "equation x = -1.58113883; x = 1.58113883");

    // x = 2 is a vertical line, and says its solution itself.
    const Line vertical = last_line({"x = 2"});
    CHECK(describe(vertical) == "equation");
    REQUIRE(vertical.solutions.size() == 1);
    CHECK(vertical.solutions[0].value == 2);
    CHECK(describe(last_line({"2 = x"})) == "equation x = 2");
    CHECK(describe(last_line({"x = 1/2"})) == "equation x = 1/2 = 0.5");

    // 2^10 = 1024 has no result for Ans, but the lines above it can have one.
    CHECK(describe(sheet_of({"5", "x = 3", "Ans + 1", "2^10 = 1024", "Ans", "2^10 = 1000"})) ==
          Texts{"number 5", "equation", "number 4", "equation true", "number 4",
                "equation false: 1024 ≠ 1000"});

    struct Example {
        std::string_view text;
        std::string_view line;
    };
    const Example ranges[] = {
        {"x^2 = 2, x > 0", "equation x = √2 ≈ 1.414213562"},
        {"x^2 = 2, 0 > x", "equation x = -√2 ≈ -1.414213562"},
        {"x^2 = 2, x ⩾ 0", "equation x = √2 ≈ 1.414213562"},
        {"x^2 = 4, -2 <= x < 2", "equation x = -2"},
        {"x^2 = 4, 2 ≥ x > -2", "equation x = 2"},
        {"x^2 = 2, 3 ≤ x ≤ 4", "equation No solution"},
        {"x = 2, x > 3", "equation No solution"},
        {"2r = 1, r > 0", "equation r = 1/2 = 0.5"},
        {"x^2 = 2,", "unfinished: After the comma goes a range, as in 0 ≤ x ≤ 10"},
        {"x^2 = 2, 0 ≤ x ≤", "unfinished: Something is missing after ≤"},
        {"x^2 = 2, > x", "unfinished: Something is missing before >"},
        {"x^2 = 2, 0 <= x", "equation x = √2 ≈ 1.414213562"},
        {"x^2 = 1,000", "wrong: Write numbers without commas"},
        {"x^2 = 2, 3 ≤ x ≤ 1", "wrong: There is no number in this range"},
        {"x^2 = 2, x", "unfinished: After the comma goes a range, as in 0 ≤ x ≤ 10"},
        {"x^2 = 2, 1 < x < 2 < 3", "wrong: After the comma goes a range, as in 0 ≤ x ≤ 10"},
        {"x^2 = 2, 0 < y", "wrong: The range must be for x, as in 0 ≤ x ≤ 10"},
        {"x^2 = 2, 0 < x > 1", "wrong: A range goes one way, as in 0 ≤ x ≤ 10"},
        {"x^2 = 2, x < x", "wrong: An end of the range cannot use x"},
        {"x^2 = 2, x > 1/0", "wrong: Division by zero"},
        {"2^10 = 1024, x > 0", "wrong: This equation has no unknown, so it needs no range"},
    };
    for (const Example& example : ranges) {
        INFO("line: " << example.text);
        CHECK(describe(last_line({std::string(example.text)})) == example.line);
    }
    CHECK(describe(sheet_of({"b = 2", "x^2 = 2, 0 ≤ x ≤ b"})).back() ==
          "equation x = √2 ≈ 1.414213562");
    const Line missing = last_line({"x^2 = 2, 0 ≤ x ≤ b"});
    CHECK(describe(missing) == "unfinished: b is not defined");
    CHECK(missing.missing == Texts{"b"});
    CHECK(sheet::latex(*last_line({"x^2 = 4, -2 <= x < 2"}).formula) ==
          "x^{2} = 4, -2 \\leq x < 2");
}

TEST_CASE("Integral: how it is written") {
    const Names names{.variables = {"a", "b", "d"}, .functions = {"f"}};
    struct Example {
        std::string_view text;
        std::string_view meaning;
    };
    const Example examples[] = {
        {"∫(x^2, 0, 1)", "∫((x ^ 2) dx, 0, 1)"},
        {"int(x^2, 0, 1)", "∫((x ^ 2) dx, 0, 1)"},
        {"∫ (x^2, 0, 1)", "∫((x ^ 2) dx, 0, 1)"},
        {"2∫(x, 0, 1)", "(2 * ∫(x dx, 0, 1))"},
        {"∫(x, 0, 1)^2", "(∫(x dx, 0, 1) ^ 2)"},
        {"∫(a x + b, 0, pi)", "∫(((a * x) + b) dx, 0, pi)"},
        {"∫(f(x), a, b)", "∫(f(x) dx, a, b)"},
        // The d of x
        {"∫(x^2 dx, 0, 1)", "∫((x ^ 2) dx, 0, 1)"},
        {"∫(x^2·dx, 0, 1)", "∫((x ^ 2) dx, 0, 1)"},
        {"∫(2xdx, 0, 1)", "∫((2 * x) dx, 0, 1)"},
        {"∫(sin(x)dx, 0, 1)", "∫(sin(x) dx, 0, 1)"},
        {"∫(x d x, 0, 1)", "∫(x dx, 0, 1)"},
        {"∫(dx, 0, 1)", "∫(1 dx, 0, 1)"},
        {"∫(d x, 0, 1)", "∫(1 dx, 0, 1)"},
        {"∫(x^2, 0, 1) dx", "∫((x ^ 2) dx, 0, 1)"},  // after it, as in a textbook
        {"∫(t^2, 0, 1)dt + 1", "(∫((t ^ 2) dt, 0, 1) + 1)"},
        {"∫(x^2, 0, 1) b", "(∫((x ^ 2) dx, 0, 1) * b)"},
        {"∫(t dt, 0, 1) dx", "problem: This integral cannot be over both t and x"},
        {"∫(x d, 0, 1)", "∫((x * d) dx, 0, 1)"},  // d is a name of the sheet
        // Over another letter: written with dt, or the one name without a value
        {"∫(4.9t^2, 0, 2)", "∫((4.9 * (t ^ 2)) dt, 0, 2)"},
        {"∫(4.9t^2 dt, 0, 2)", "∫((4.9 * (t ^ 2)) dt, 0, 2)"},
        {"∫(a t, 0, 1)", "∫((a * t) dt, 0, 1)"},
        {"∫(a x t dt, 0, 1)", "problem: x cannot be used in an integral over t yet"},
        {"∫(u v, 0, 1)",
         "problem: Write du or dv after what is integrated, to say what the integral is over"},
        {"∫(x^2, x, 0, 1)", "∫((x ^ 2) dx, 0, 1)"},  // as on a TI-84
        {"∫(t^2, t, 0, 1)", "∫((t ^ 2) dt, 0, 1)"},
        {"∫(t^2 dt, x, 0, 1)", "problem: This integral cannot be over both t and x"},
        // What is wrong, or not finished
        {"∫", "unfinished: Write an integral as ∫(x^2, 0, 1)"},
        {"∫(", "unfinished: Fill in the empty box"},
        {"∫(x^2, 0", "unfinished: An integral needs its two ends, as in ∫(x^2, 0, 1)"},
        {"∫(x^2, 0, 1", "∫((x ^ 2) dx, 0, 1)"},  // closed at the end, as other parentheses
        {"∫x", "problem: Write an integral as ∫(x^2, 0, 1)"},
        {"∫(x^2)", "problem: An integral needs its two ends, as in ∫(x^2, 0, 1)"},
        {"∫(x^2, 1)", "problem: An integral needs its two ends, as in ∫(x^2, 0, 1)"},
        {"∫(x, 0, 1, 2, 3)", "problem: An integral has three parts, as in ∫(x^2, 0, 1)"},
        {"∫(x, 1 + 1, 0, 1)", "problem: An integral has three parts, as in ∫(x^2, 0, 1)"},
        {"∫(t, 0, x)", "problem: The ends of an integral cannot use x"},
        {"∫(∫(x, 0, 1), 0, 1)", "problem: An integral inside an integral cannot be calculated yet"},
    };
    for (const Example& example : examples) {
        INFO("text: " << example.text);
        CHECK(read(example.text, names) == example.meaning);
    }
    CHECK(sheet::latex(*last_line({"∫(x^2, 0, 1)"}).formula) == "\\int_{0}^{1} x^{2}\\,dx");
    CHECK(sheet::latex(*last_line({"∫(x^2 - x, 0, 1)"}).formula) ==
          "\\int_{0}^{1} (x^{2} - x)\\,dx");
    CHECK(sheet::latex(*last_line({"A = ∫(4.9t^2, 0, 2)"}).formula) ==
          "A = \\int_{0}^{2} 4.9t^{2}\\,dt");
    // The r does not belong to the dx.
    CHECK(sheet::latex(*last_line({"r = 3", "∫(x^2, 0, 1) r"}).formula) ==
          "\\int_{0}^{1} x^{2}\\,dx \\cdot r");
}

TEST_CASE("Integral: its value in a line") {
    struct Example {
        std::string_view text;
        std::string_view line;
    };
    const Example examples[] = {
        {"∫(x^2, 0, 1)", "number 1/3 ≈ 0.3333333333"},
        {"∫(1/(1 + x^2), 0, 1)", "number π/4 ≈ 0.7853981634"},
        {"∫(x^2, 0, sqrt(3))", "number √3 ≈ 1.732050808"},
        {"∫(sin(x), 0, pi)", "number 2"},
        {"∫(sin(x), 0, 2pi)", "number 0"},
        {"∫(ln(x), 0, 1)", "number -1"},
        {"∫(x, 1, 0)", "number -1/2 = -0.5"},
        {"∫(x, 0, 0)", "number 0"},
        {"∫(4.9t^2, 0, 2)", "number 13.06666667"},  // 4.9 is a decimal
        {"∫(e^(-x^2), -10, 10)", "number 1.772453851"},
        {"2∫(x, 0, 1)", "number 1"},
        {"∫(x, 0, 1) + ∫(x, 1, 2)", "number 2"},
        {"∫(1/x, 0, 1)", "wrong: This integral is infinite"},
        {"∫(tan(x), 0, 2)", "wrong: This integral is infinite"},
        {"∫(sqrt(x), -1, 1)",
         "wrong: There is no value at x = −1, so this integral cannot be calculated"},
        {"∫(sqrt(t), -1, 1)",
         "wrong: There is no value at t = −1, so this integral cannot be calculated"},
        {"∫(x, 0, 1/0)", "wrong: Division by zero"},
        // Not in this step (docs/07-mac-app.md, section 3)
        {"y = ∫(x, 0, 1)", "wrong: An integral cannot be used in a curve yet"},
        {"x + ∫(t, 0, 1)", "wrong: An integral cannot be used in a curve yet"},
        {"h(x) = ∫(t, 0, 1) + x", "wrong: An integral cannot be used in a function yet"},
        // In an equation
        {"∫(x^2, 0, 1) = x", "equation x = 1/3 ≈ 0.3333333333"},
        {"∫(x, 0, 2) = 2", "equation true"},
        {"∫(a x, 0, 1) = 2",
         "wrong: a is inside an integral, so this equation cannot be solved yet"},
        {"∫(x, 0, b) = 2", "wrong: b is inside an integral, so this equation cannot be solved yet"},
        {"f(x, y) = x", "wrong: A function can only have one value yet, as in f(x) = x^2"},
    };
    for (const Example& example : examples) {
        INFO("line: " << example.text);
        CHECK(describe(last_line({std::string(example.text)})) == example.line);
    }
    // The ends and what is integrated can use the other lines, and sliders.
    CHECK(describe(sheet_of({"b = 2", "∫(x, 0, b)", "c = 3", "∫(c, 0, b)"})) ==
          Texts{"variable", "number 2", "variable", "number 6"});
    CHECK(describe(sheet_of({"f(x) = x^2", "g(x) = x", "∫(g(x) - f(x), 0, 1)"})).back() ==
          "number 1/6 ≈ 0.1666666667");
    CHECK(describe(sheet_of({"A = ∫(sin(x), 0, pi)", "A + 1"})) == Texts{"variable 2", "number 3"});
    // ∫ y dx, where a line says what y is. Otherwise y is a name like any other.
    const Texts of_y{"y = x^2",       "∫(y, 0, 1)",       "∫(y dx, 0, 1)",
                     "∫(x y, 0, 1)",  "∫(y', 0, 3)",      "∫(y dy, 0, 1)",
                     "∫(y, y, 0, 1)", "a ∫(y, 0, 1) = 2", "∫(y dt, 0, 1)"};
    CHECK(describe(sheet_of(of_y)) ==
          Texts{"curve", "number 1/3 ≈ 0.3333333333", "number 1/3 ≈ 0.3333333333",
                "number 1/4 = 0.25", "number 9", "number 1/2 = 0.5", "number 1/2 = 0.5",
                "equation a = 6", "wrong: x cannot be used in an integral over t yet"});
    CHECK(latex(*sheet_of(of_y).lines()[1].formula) == "\\int_{0}^{1} y\\,dx");
    CHECK(describe(last_line({"∫(y, 0, 1)"})) == "number 1/2 = 0.5");
    // Between the smallest numbers that a double can have. Once, this did not end.
    CHECK(describe(last_line({"∫(x/10^40, -10^-323, 10^-323)"})) == "number 0");
    // Numbers whose squares are infinite or 0. Once, these were 0.
    CHECK_THAT(last_line({"∫(e^x, 0, 700)"}).value.value_or(0),
               WithinRel(std::exp(700.0) - 1, 1e-12));
    for (const int power : {-300, -200, -100, 100, 200, 300}) {
        const std::string factor = "10^" + std::to_string(power);
        INFO("factor: " << factor);
        CHECK_THAT(last_line({"∫(" + factor + " (x^2), 0, 3)"}).value.value_or(0),
                   WithinRel(9 * std::pow(10, power), 1e-12));
    }
    const Line missing = last_line({"∫(x, 0, b)"});
    CHECK(describe(missing) == "unfinished: b is not defined");
    CHECK(missing.missing == Texts{"b"});
}

TEST_CASE("Integral: what the graph needs to shade it") {
    const Sheet sheet =
        sheet_of({"∫(x^2, 0, 1)", "A = ∫(sin(x), 0, pi)", "f(x) = x^2", "g(x) = x",
                  "∫(g(x) - f(x), 0, 1)", "b = 2", "∫(x, 0, b)", "∫(x^3, -1, 1)", "2∫(x, 0, 1)",
                  "∫(sin(x), 0, 2pi)", "∫(4.9t^2, 0, 2)", "int(x, sqrt(3), 2pi)"});
    const auto integral = [&sheet](std::size_t i) {
        INFO("line " << i);
        REQUIRE(sheet.lines()[i].integral.has_value());
        return *sheet.lines()[i].integral;
    };
    // The ends, the area, and where the ends are in the text
    const sheet::LineIntegral square = integral(0);
    CHECK(square.from == 0);
    CHECK(square.to == 1);
    CHECK_THAT(square.area, WithinRel(1.0 / 3, 1e-14));
    CHECK_FALSE(square.below);
    CHECK(square.area_text == "1/3 ≈ 0.3333333333");
    CHECK(square.variable == "x");
    const std::string& text = sheet.lines()[0].text;
    CHECK(text.substr(square.from_start, square.from_end - square.from_start) == "0");
    CHECK(text.substr(square.to_start, square.to_end - square.to_start) == "1");
    CHECK(square.from_draggable);
    CHECK(square.to_draggable);
    CHECK_FALSE(square.first.has_value());

    const sheet::LineIntegral named = integral(1);  // A = ∫(sin(x), 0, pi)
    CHECK(named.from_start == 16);
    CHECK(named.to_start == 19);
    CHECK(named.to_end == 21);
    CHECK(named.to_draggable);  // pi is no name of the sheet

    const sheet::LineIntegral between = integral(4);
    CHECK(between.first == 3);  // g, then f
    CHECK(between.second == 2);
    CHECK_FALSE(integral(6).to_draggable);  // b
    CHECK(integral(6).from_draggable);

    // Below the axis, the area counts too.
    const sheet::LineIntegral cube = integral(7);
    CHECK(cube.below);
    CHECK(cube.area_text == "1/2 = 0.5");
    CHECK_FALSE(sheet.lines()[8].integral.has_value());  // not just an integral
    const sheet::LineIntegral sine = integral(9);
    CHECK(sheet.lines()[9].value == 0);
    CHECK(sine.area_text == "4");
    CHECK(sine.below);
    CHECK(integral(10).variable == "t");
    CHECK(integral(10).area_text == "13.06666667");
    const sheet::LineIntegral root = integral(11);
    CHECK(root.from == std::sqrt(3.0));
    CHECK(root.to == 2 * std::numbers::pi);
    CHECK(sheet.lines()[11].text.substr(root.from_start, root.from_end - root.from_start) ==
          "sqrt(3)");

    // An integral without a value is on the graph too: a dragged end can be dragged back.
    const Sheet without = sheet_of({"∫(1/x, 0, 2)", "∫(sqrt(x), -1, 1)", "A = ∫(tan(x), 0, 2)",
                                    "∫(x, 1, 1)", "∫(x, 0, 1/0)", "∫(x, ln(-1), 1)"});
    for (const std::size_t i : {0UZ, 1UZ, 2UZ}) {
        INFO("line " << i);
        const sheet::Line& line = without.lines()[i];
        CHECK(line.kind == LineKind::Wrong);
        CHECK_FALSE(line.value.has_value());
        REQUIRE(line.integral.has_value());
        CHECK(std::isnan(line.integral->area));
        CHECK(line.integral->area_text.empty());
        CHECK(line.integral->from_draggable);
        CHECK(line.integral->to_draggable);
    }
    CHECK(without.lines()[0].problem.message == "This integral is infinite");
    CHECK(without.lines()[0].integral->from == 0);
    CHECK(without.lines()[0].integral->to == 2);
    CHECK(without.lines()[0].integral->from_start == 9);  // the 0 in ∫(1/x, 0, 2); ∫ has 3 bytes
    CHECK(without.lines()[1].integral->from == -1);
    CHECK(without.integrand_at(0, 0.5) == 2);
    CHECK(without.lines()[3].value == 0);
    CHECK(without.lines()[3].integral->from == without.lines()[3].integral->to);
    CHECK_FALSE(without.lines()[4].integral.has_value());  // an end without a value
    CHECK_FALSE(without.lines()[5].integral.has_value());

    // What is integrated, as a value and as a curve
    CHECK(sheet.integrand_at(0, 0.5) == 0.25);
    CHECK(sheet.integrand_at(10, 1) == 4.9);
    CHECK(std::isnan(sheet.integrand_at(2, 1)));  // f(x) = x^2 has no integral
    const std::vector<Point> curve = sheet.integrand_curve(0, 0, 1, 11, 0.01);
    REQUIRE(curve.size() == 11);
    CHECK(curve[5].x == 0.5);
    CHECK(curve[5].y == 0.25);
    CHECK(sheet.integrand_curve(2, 0, 1, 11, 0.01).empty());

    // Its zeros, maxima and minima, where a dragged end stops: those of x^3 from -1 to 1
    const sheet::Search search{.from = -2, .to = 2, .count = 401, .y_scale = 4};
    const std::size_t cube_line[] = {7};
    const std::vector<sheet::SpecialPoint> found = sheet.points(cube_line, {}, search);
    REQUIRE(found.size() == 1);
    CHECK(found[0].kind == sheet::PointKind::Zero);
    CHECK(found[0].x == 0);
    CHECK(found[0].line == 7);
    const std::size_t sine_line[] = {9};
    // sin(x) from -2 to 2: a minimum, a zero and a maximum
    CHECK(sheet.points(sine_line, {}, search).size() == 3);
}

TEST_CASE("Integral: the positions of the tokens") {
    const sheet::Tokens read = sheet::tokenize("A = ∫(x², 0, 1)");
    REQUIRE_FALSE(read.problem.has_value());
    const std::vector<sheet::Token>& tokens = read.tokens;
    REQUIRE(tokens.size() == 15);  // A = ∫ ( x ^ ( 2 ) , 0 , 1 ) and the end
    CHECK(tokens[2].kind == sheet::TokenKind::Integral);
    CHECK(tokens[2].from == 4);
    CHECK(tokens[2].to == 7);  // ∫ has 3 bytes
    CHECK(tokens[4].from == 8);
    for (std::size_t i = 5; i < 9; ++i) {  // all of ^(2) is the ²
        CHECK(tokens[i].from == 9);
        CHECK(tokens[i].to == 11);
    }
    CHECK(tokens.back().kind == sheet::TokenKind::End);
    CHECK(tokens.back().from == 18);
}

TEST_CASE("Sheet: the value under the pointer") {
    const Sheet sheet = sheet_of({"f(x) = 1/x", "y = x^2", "ln(x)"});
    CHECK(sheet.value_at(0, 4) == 0.25);
    CHECK(std::isnan(sheet.value_at(0, 0)));
    CHECK(sheet.value_at(1, -3) == 9);
    CHECK_THAT(sheet.value_at(2, std::numbers::e), WithinRel(1.0, 1e-15));
}

TEST_CASE("C interface: the same sheet, for Swift") {
    const char* const texts[] = {"f(x) = a/x", "a = 3", "f(2)", "m x + b", "1/0", "", "√x"};
    CalcSheet* const made = calc_sheet_create(texts, std::size(texts), false, nullptr, 0, nullptr);

    const CalcLine function = calc_sheet_line(made, 0);
    CHECK(function.kind == CalcLineFunction);
    CHECK(function.name == std::string("f"));
    CHECK(function.has_curve);
    CHECK(std::isnan(function.value));
    CHECK(function.result == nullptr);
    // f(x) = a/x: the name, (x), the sign and a fraction with two parts
    REQUIRE(function.formula != nullptr);
    CHECK(function.formula->kind == CalcFormulaRow);
    REQUIRE(function.formula->part_count == 4);
    CHECK(function.formula->parts[0].kind == CalcFormulaName);
    CHECK(function.formula->parts[0].text == std::string("f"));
    CHECK(function.formula->parts[1].kind == CalcFormulaParentheses);
    CHECK(function.formula->parts[2].text == std::string("="));
    const CalcFormula fraction = function.formula->parts[3];
    CHECK(fraction.kind == CalcFormulaFraction);
    REQUIRE(fraction.part_count == 2);
    CHECK(fraction.parts[1].text == std::string("x"));

    CHECK(calc_sheet_line(made, 1).adjustable);
    CHECK(calc_sheet_line(made, 1).value == 3);
    const CalcLine number = calc_sheet_line(made, 2);
    CHECK(number.kind == CalcLineNumber);
    CHECK(number.result_text == std::string("3/2 = 1.5"));
    REQUIRE(number.result != nullptr);
    CHECK(number.result->kind == CalcFormulaRow);  // 3/2 = 1.5
    REQUIRE(number.result->part_count == 3);
    CHECK(number.result->parts[0].kind == CalcFormulaFraction);
    CHECK(number.result->parts[1].text == std::string("="));
    CHECK(number.result->parts[2].text == std::string("1.5"));
    CHECK_FALSE(number.decimal);
    REQUIRE(number.copy_count == 2);
    CHECK(number.copies[0] == std::string("3/2"));
    CHECK(number.copies[1] == std::string("1.5"));
    const CalcLine unfinished = calc_sheet_line(made, 3);
    CHECK(unfinished.kind == CalcLineUnfinished);
    CHECK(unfinished.problem.message == std::string("m and b are not defined"));
    REQUIRE(unfinished.missing_count == 2);
    CHECK(unfinished.missing[0] == std::string("m"));
    CHECK(calc_sheet_line(made, 4).kind == CalcLineWrong);
    const CalcProblem problem = calc_sheet_line(made, 4).problem;
    CHECK(problem.message == std::string("Division by zero"));
    CHECK((problem.from == 2 && problem.to == 3 && !problem.can_wait));  // the 0 of 1/0
    CHECK(problem.instead == std::string(""));
    // The same place in the line as it is seen: a fraction, whose second row is the 0
    REQUIRE(calc_sheet_line(made, 4).typed.count == 1);
    const CalcTypedItem over_zero = calc_sheet_line(made, 4).typed.items[0];
    CHECK((over_zero.from == 0 && over_zero.to == 3));
    REQUIRE(over_zero.row_count == 2);
    REQUIRE(over_zero.rows[1].count == 1);
    CHECK((over_zero.rows[1].items[0].from == 2 && over_zero.rows[1].items[0].to == 3));
    CHECK(calc_sheet_line(made, 5).kind == CalcLineEmpty);
    CHECK(calc_sheet_line(made, 5).formula == nullptr);

    CHECK(calc_sheet_value(made, 0, 6) == 0.5);
    CHECK(calc_sheet_slope(made, 0, 1) == -3);        // a/x has the slope -a/x^2
    CHECK(std::isnan(calc_sheet_slope(made, 2, 1)));  // a number has no curve
    const std::size_t curves[] = {0, 6};
    std::size_t special_count = 0;
    const CalcSpecialPoint* special =
        calc_sheet_points(made, curves, 2, curves, 2, -4, 4, 101, 8, &special_count);
    REQUIRE(special_count == 2);  // √x ends at 0, and crosses 3/x at 3^(2/3)
    CHECK(special[0].kind == CalcPointZero);
    CHECK(special[0].line == 6);
    CHECK(special[0].x == 0);
    CHECK(special[1].kind == CalcPointIntersection);
    CHECK(special[1].line == 0);
    CHECK(special[1].other == 6);
    CHECK_THAT(special[1].x, WithinRel(std::cbrt(9.0), 1e-12));
    std::size_t count = 0;
    const CalcPoint* points = calc_sheet_curve(made, 0, 1, 3, 3, 0.1, &count);
    REQUIRE(count == 3);
    CHECK(points[2].x == 3);
    CHECK(points[2].y == 1);
    points = calc_sheet_curve(made, 2, 1, 3, 3, 0.1, &count);  // a number has no curve
    CHECK(count == 0);
    double low = 0;
    double high = 0;
    CHECK(calc_sheet_good_range(made, 6, 0, 4, &low, &high));
    CHECK(low == 0);
    CHECK(high == 2);
    CHECK_FALSE(calc_sheet_good_range(made, 6, -4, -1, &low, &high));
    calc_sheet_destroy(made);

    const char* const curves_of_y[] = {"x", "y = x^2", "y'", "∫(y, 0, 1)"};
    CalcSheet* const with_y =
        calc_sheet_create(curves_of_y, std::size(curves_of_y), false, nullptr, 0, nullptr);
    CHECK_FALSE(calc_sheet_line(with_y, 1).uses_y);
    CHECK(calc_sheet_line(with_y, 2).uses_y);
    CHECK(calc_sheet_line(with_y, 2).y_line == 1);
    CHECK(calc_sheet_line(with_y, 2).curve_name == std::string("y'"));
    CHECK(calc_sheet_derivative_text(with_y, 1) == std::string("y'"));
    CHECK(calc_sheet_integrand_text(with_y, 1) == std::string("y"));
    CHECK(calc_sheet_derivative_text(with_y, 3) == std::string(""));
    // ∫ y dx: the dx that is seen is the one that is calculated.
    const CalcTypedRow typed = calc_sheet_line(with_y, 3).typed;
    REQUIRE(typed.count == 1);
    CHECK(typed.items[0].text == std::string("x"));
    calc_sheet_destroy(with_y);

    CalcSheet* const empty = calc_sheet_create(nullptr, 0, true, nullptr, 0, nullptr);
    calc_sheet_destroy(empty);

    const char* const equations[] = {"x^2 = 2", "sin(x) = 0", "2r = 1", "2^10 = 1024"};
    CalcSheet* const solved =
        calc_sheet_create(equations, std::size(equations), false, nullptr, 0, nullptr);
    const CalcLine square = calc_sheet_line(solved, 0);
    CHECK(square.kind == CalcLineEquation);
    CHECK(square.result == nullptr);
    CHECK(square.unknown == std::string("x"));
    REQUIRE(square.row_count == 2);
    CHECK(square.rows[1].text == std::string("x = √2 ≈ 1.414213562"));
    REQUIRE(square.rows[1].formula != nullptr);
    CHECK(square.rows[1].formula->kind == CalcFormulaRow);
    REQUIRE(square.rows[1].copy_count == 2);
    CHECK(square.rows[1].copies[0] == std::string("√2"));
    REQUIRE(square.solution_count == 2);
    CHECK(square.solutions[1].value == std::sqrt(2.0));
    CHECK(square.solutions[1].period == 0);
    const CalcLine periodic = calc_sheet_line(solved, 1);
    REQUIRE(periodic.solution_count == 1);
    CHECK(periodic.solutions[0].period == std::numbers::pi);
    REQUIRE(periodic.row_count == 2);
    CHECK(periodic.rows[1].copy_count == 0);  // k ∈ ℤ
    CHECK(calc_sheet_line(solved, 2).unknown == std::string("r"));
    const CalcLine check = calc_sheet_line(solved, 3);
    CHECK(check.unknown == std::string(""));
    REQUIRE(check.row_count == 1);
    CHECK(check.rows[0].formula->kind == CalcFormulaText);
    CHECK(check.rows[0].text == std::string("true"));
    calc_sheet_destroy(solved);

    const char* const angles[] = {"sin(30)", "y = sin(x)", "1 + 1"};
    CalcSheet* const in_radians =
        calc_sheet_create(angles, std::size(angles), false, nullptr, 0, nullptr);
    const CalcLineHint hint = calc_sheet_line(in_radians, 0).hint;
    CHECK(hint.message == std::string("30 radians, not 30°"));
    CHECK(hint.written == std::string("sin(30°)"));
    CHECK(hint.write_button == std::string("Write 30°"));
    CHECK(hint.other_button == std::string(""));
    CHECK(hint.use_button == std::string("Use Degrees"));
    CHECK(calc_sheet_line(in_radians, 1).hint.message == std::string(""));
    CHECK(calc_sheet_line(in_radians, 1).wave);
    CHECK_FALSE(calc_sheet_line(in_radians, 0).wave);
    CHECK(calc_sheet_uses_angles(in_radians));
    calc_sheet_destroy(in_radians);

    const char* const decimals[] = {"2.5 * 3", "sqrt(18)"};
    CalcSheet* const decimal =
        calc_sheet_create(decimals, std::size(decimals), false, nullptr, 0, nullptr);
    CHECK_FALSE(calc_sheet_uses_angles(decimal));
    CHECK(calc_sheet_line(decimal, 0).decimal);
    CHECK(calc_sheet_line(decimal, 0).result_text == std::string("7.5"));
    CHECK_FALSE(calc_sheet_line(decimal, 1).decimal);
    CHECK(calc_sheet_line(decimal, 1).result_text == std::string("3√2 ≈ 4.242640687"));
    calc_sheet_destroy(decimal);

    char label[16] = "unchanged";
    CHECK(calc_exact_label(std::sqrt(3.0), label, sizeof label));
    CHECK(label == std::string("√3"));
    CHECK_FALSE(calc_exact_label(1.5, label, sizeof label));  // written as a decimal
    CHECK_FALSE(calc_exact_label(std::sqrt(3.0), label, 3));  // √3 and its 0 need 5 bytes

    char input[16] = "unchanged";
    CHECK(calc_exact_input(std::sqrt(3.0), input, sizeof input));
    CHECK(input == std::string("sqrt(3)"));
    CHECK(calc_exact_input(std::numbers::pi / 2, input, sizeof input));
    CHECK(input == std::string("pi/2"));
    CHECK(calc_exact_input(-1.0 / 3, input, sizeof input));
    CHECK(input == std::string("-1/3"));
    CHECK_FALSE(calc_exact_input(std::numbers::e, input, sizeof input));

    const char* const integrals[] = {"f(x) = x^2",    "g(x) = x", "∫(g(x) - f(x), 0, 1)",
                                     "∫(x^3, -1, b)", "b = 1",    "2"};
    CalcSheet* const shaded =
        calc_sheet_create(integrals, std::size(integrals), false, nullptr, 0, nullptr);
    const CalcLine between = calc_sheet_line(shaded, 2);
    REQUIRE(between.integral != nullptr);
    CHECK(between.integral->between);
    CHECK(between.integral->first == 1);
    CHECK(between.integral->second == 0);
    CHECK(between.integral->area_text == std::string("1/6 ≈ 0.1666666667"));
    CHECK(between.integral->variable == std::string("x"));
    CHECK(between.formula->kind == CalcFormulaIntegral);
    REQUIRE(between.formula->part_count == 4);
    CHECK(between.formula->parts[3].text == std::string("x"));
    const CalcLine cube = calc_sheet_line(shaded, 3);
    REQUIRE(cube.integral != nullptr);
    CHECK(cube.value == 0);
    CHECK_FALSE(cube.integral->between);
    CHECK(cube.integral->below);
    CHECK_THAT(cube.integral->area, WithinRel(0.5, 1e-15));
    CHECK(cube.integral->from == -1);
    CHECK(cube.integral->from_draggable);
    CHECK_FALSE(cube.integral->to_draggable);
    CHECK(cube.integral->to_start == 13);  // the b of ∫(x^3, -1, b), whose ∫ has 3 bytes
    CHECK(cube.integral->to_end == 14);
    CHECK(calc_sheet_line(shaded, 5).integral == nullptr);
    CHECK(calc_sheet_integrand_value(shaded, 3, 2) == 8);
    CHECK(std::isnan(calc_sheet_integrand_value(shaded, 5, 2)));
    std::size_t integrand_count = 0;
    const CalcPoint* integrand =
        calc_sheet_integrand_curve(shaded, 3, -1, 1, 3, 0.1, &integrand_count);
    REQUIRE(integrand_count == 3);
    CHECK(integrand[0].y == -1);
    CHECK(integrand[2].y == 1);
    calc_sheet_destroy(shaded);
}
