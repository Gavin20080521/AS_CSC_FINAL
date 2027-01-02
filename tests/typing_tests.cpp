// Tests for typing in the Mac app (step 21): what belongs to a fraction, an exponent and a root
// when it is typed right after it, and 30°. The rules are in docs/07-mac-app.md, section 3.

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <format>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

#include "calc/expr/trig.hpp"
#include "calc/sheet/evaluator.hpp"
#include "calc/sheet/reader.hpp"
#include "calc/sheet/sheet.hpp"

using namespace calc;
using sheet::Line;
using sheet::Names;
using sheet::Sheet;

namespace {

const Names kNames{.variables = {"a", "b", "c", "g", "h", "k", "n", "r", "t", "y"},
                   .functions = {"f"}};

// How the text is read, as in "((x ^ 3) - (a * x))", or why it cannot be read.
std::string read(std::string_view text, const Names& names = kNames) {
    const sheet::Tokens tokens = sheet::tokenize(text);
    if (tokens.problem) return "problem: " + tokens.problem->message;
    const auto expression = sheet::read_expression(tokens.tokens, names);
    if (expression) return to_text(**expression);
    return (expression.error().unfinished ? "unfinished: " : "problem: ") +
           expression.error().message;
}

// The values of an expression for a few x, with a = 0.7, b = -3.1 and so on.
std::vector<double> values(const std::string& text) {
    static const std::vector<std::string> kDefinitions{"a = 0.7", "b = -3.1", "c = 0.6", "g = 9.8",
                                                       "h = 4.2", "k = 1.3",  "r = 1.9"};
    std::vector<std::string> texts = kDefinitions;
    texts.push_back("y = " + text);
    const Sheet sheet(texts, expr::AngleMode::Radians);
    INFO("text: " << text << ", " << sheet.lines().back().problem.message);
    REQUIRE(sheet.lines().back().has_curve());
    std::vector<double> all;
    for (const double x : {0.3, 0.9, 1.7, 2.9}) {
        all.push_back(sheet.value_at(texts.size() - 1, x));
    }
    return all;
}

bool same(const std::vector<double>& one, const std::vector<double>& other) {
    return std::ranges::equal(one, other, [](double a, double b) {
        if (std::isnan(a) || std::isnan(b)) return std::isnan(a) && std::isnan(b);
        return std::fabs(a - b) <= 1e-9 * std::max(1.0, std::fabs(b));
    });
}

}  // namespace

// Common formulas: what is meant | typed with every parenthesis that a TI-84 needs | typed with
// parentheses around sums only, if that is different.
constexpr std::string_view kFormulas = R"(
(1/2)*x+3 | 1/2x+3
(2/3)*x-1 | 2/3x-1
-(3/4)*x+2 | -3/4x+2
(1/2)*x^2 | 1/2x^2
(1/3)*x^3-2*x | 1/3x^3-2x
x^2-4*x+3 | x^2-4x+3
(x+1)/(x-2) | (x+1)/(x-2)
1/x+2 | 1/x+2
2/(x-1)+3 | 2/(x-1)+3
1/(2*x) | 1/(2x) | 1/2x
3/(2*x) | 3/(2x) | 3/2x
(-b+sqrt(b^2-4*a*c))/(2*a) | (-b+sqrt(b^2-4a*c))/(2a) | (-b+sqrt(b^2-4a*c))/2a
-b/(2*a) | -b/(2a) | -b/2a
x^2/4+r^2/9 | x^2/4+r^2/9
sqrt(x)/x | sqrt(x)/x
2*sqrt(x) | 2sqrt(x)
3*sqrt(2)*x | 3sqrt(2)x
(sqrt(2)/2)*x | sqrt(2)/2x
x^2*r | x^2r
2*x^2*r^3 | 2x^2r^3
6*x^2/(2*x) | 6x^2/(2x) | 6x^2/2x
(x+1)^2/4 | (x+1)^2/4
(x+1)/(2*x) | (x+1)/(2x) | (x+1)/2x
2*x/(x+1) | 2x/(x+1)
1/(x*r) | 1/(x*r) | 1/xr
(x+r)/(x*r) | (x+r)/(x*r) | (x+r)/xr
1/(x^2*r) | 1/(x^2r) | 1/x^2r
x/r+r/x | x/r+r/x
1/x-1/(x+1) | 1/x-1/(x+1)
1/(x*(x+1)) | 1/(x(x+1)) | 1/x(x+1)
(2*x+1)*(x-3) | (2x+1)(x-3)
x*(x-1)*(x-2) | x(x-1)(x-2)
(k/2)*(a+h) | k/2(a+h)
x*(x+1)/2 | x(x+1)/2
x*(x+1)*(2*x+1)/6 | x(x+1)(2x+1)/6
a*(1-r^x)/(1-r) | a(1-r^x)/(1-r)
3*2^x | 3*2^x
2^(3*x) | 2^(3x) | 2^3x
e^(2*x) | e^(2x) | e^2x
e^(-2*x) | e^(-2x) | e^-2x
e^(-0.5*x) | e^(-0.5x) | e^-0.5x
100*e^(-0.2*x) | 100e^(-0.2x) | 100e^-0.2x
5*e^(k*x) | 5e^(k*x) | 5e^kx
100*e^(r*x) | 100e^(r*x) | 100e^rx
x*e^(-x) | xe^-x
x^2*e^x | x^2e^x
x^2*e^(-x) | x^2e^-x
e^x*sin(x) | e^xsin(x)
e^(-x)*cos(x) | e^-xcos(x)
e^(-0.1*x)*sin(2*x) | e^(-0.1x)sin(2x) | e^-0.1xsin(2x)
e^(2*x)*cos(3*x) | e^(2x)cos(3x) | e^2xcos(3x)
1/(1+e^(-x)) | 1/(1+e^-x)
(e^x+e^(-x))/2 | (e^x+e^-x)/2
e^(-x^2/2)/sqrt(2*pi) | e^(-x^2/2)/sqrt(2pi)
(1/sqrt(2*pi))*e^(-x^2/2) | 1/sqrt(2pi)e^(-x^2/2)
e^(-x^2) | e^-x^2
1000*1.05^x | 1000*1.05^x
1000*(1+0.05/12)^(12*x) | 1000(1+0.05/12)^(12x) | 1000(1+0.05/12)^12x
1000*(1+r/12)^(12*x) | 1000(1+r/12)^(12x) | 1000(1+r/12)^12x
(1+1/x)^x | (1+1/x)^x
ln(x)/x | ln(x)/x
ln(x)/ln(2) | ln(x)/ln(2)
x*ln(x)-x | xln(x)-x
x^2*ln(x) | x^2ln(x)
(x^2/2)*ln(x)-x^2/4 | x^2/2ln(x)-x^2/4
1/(x*ln(x)) | 1/(xln(x)) | 1/xln(x)
3*10^8*x | 3*10^8x
10^(2*x) | 10^(2x) | 10^2x
2*sin(3*x)+1 | 2sin(3x)+1
sin(x)/x | sin(x)/x
1/sin(x) | 1/sin(x)
sin(x)^2+cos(x)^2 | sin(x)^2+cos(x)^2
x/2-sin(2*x)/4 | x/2-sin(2x)/4
sin(2*x)/(2*x) | sin(2x)/(2x) | sin(2x)/2x
(1-cos(x))/x^2 | (1-cos(x))/x^2
sin((pi/2)*x) | sin(pi/2x)
3*cos((2*pi/5)*x) | 3cos(2pi/5x)
x*sin(1/x) | xsin(1/x)
x^2*sin(x) | x^2sin(x)
tan(x)/(1+x^2) | tan(x)/(1+x^2)
(x/2)*sin(x) | x/2sin(x)
(4/3)*pi*r^3 | 4/3pi*r^3
pi*r^2*h | pi*r^2h
(1/3)*pi*r^2*h | 1/3pi*r^2h
x/(2*pi) | x/(2pi) | x/2pi
(1/(2*pi))*sqrt(k/x) | 1/(2pi)sqrt(k/x) | 1/2pi sqrt(k/x)
(1/2)*g*x^2 | 1/2g*x^2
x^2/(2*g) | x^2/(2g) | x^2/2g
x-g*x^2/(2*r^2) | x-g*x^2/(2r^2) | x-g*x^2/2r^2
k*x/r^2 | k*x/r^2
a*b/(a+b) | a*b/(a+b)
1/a+1/b | 1/a+1/b
(5/9)*(x-32) | 5/9(x-32)
(9/5)*x+32 | 9/5x+32
x/60*1000 | x/60*1000
1/3+1/4+x | 1/3+1/4+x
3/4*8*x | 3/4*8x
100/4/5*x | 100/4/5*x
(6/2)*(1+x) | 6/2(1+x)
2^3*(4+x) | 2^3(4+x)
(x-a)/(b/sqrt(k)) | (x-a)/(b/sqrt(k))
e^(-(x-a)^2/(2*b^2)) | e^(-(x-a)^2/(2b^2)) | e^(-(x-a)^2/2b^2)
x^a*r^b | x^a*r^b | x^ar^b
(1+r/k)^(k*x) | (1+r/k)^(k*x) | (1+r/k)^kx
sqrt(3)*x^2/4 | sqrt(3)x^2/4
(sqrt(3)/4)*x^2 | sqrt(3)/4x^2
)";

TEST_CASE("Typing: common formulas") {
    std::istringstream rows{std::string(kFormulas)};
    std::vector<std::string> different;
    int count = 0;
    for (std::string row; std::getline(rows, row);) {
        if (row.empty()) continue;
        const std::size_t first = row.find(" | ");
        const std::size_t second = row.find(" | ", first + 3);
        const std::vector<double> meant = values(row.substr(0, first));
        const std::string full =
            row.substr(first + 3, second == row.npos ? second : second - first - 3);
        INFO("formula: " << row);
        CHECK(same(values(full), meant));
        if (second != row.npos && !same(values(row.substr(second + 3)), meant)) {
            different.push_back(row.substr(second + 3));
        }
        ++count;
    }
    CHECK(count == 106);
    // A fraction of two numbers is a coefficient: these three need their parentheses.
    CHECK(different == std::vector<std::string>{"1/2x", "3/2x", "1/2pi sqrt(k/x)"});
}

TEST_CASE("Typing: what belongs to a fraction, an exponent and a root") {
    struct Example {
        std::string_view text;
        std::string_view meaning;
    };
    const Example examples[] = {
        // A fraction of two numbers is a coefficient; π, e, √2 and ln(2) are numbers too
        {"1/2x+3", "(((1 / 2) * x) + 3)"},
        {"-3/4x", "(((-3) / 4) * x)"},
        {"4/3pi r^3", "(((4 / 3) * pi) * (r ^ 3))"},
        {"sqrt(2)/2x", "((sqrt(2) / 2) * x)"},
        {"1/√2 x", "((1 / sqrt(2)) * x)"},
        {"ln(2)/2x", "((ln(2) / 2) * x)"},
        {"e^2/3x", "(((e ^ 2) / 3) * x)"},
        {"2pi/5x", "(((2 * pi) / 5) * x)"},
        {"1/2x(x+1)", "(((1 / 2) * x) * (x + 1))"},
        // Below any other fraction the letters stay
        {"(x+1)/2a", "((x + 1) / (2 * a))"},
        {"x/2pi", "(x / (2 * pi))"},
        {"x/ya/b", "((x / (y * a)) / b)"},
        {"1/x^2r", "(1 / ((x ^ 2) * r))"},
        {"e^x/2x", "((e ^ x) / (2 * x))"},
        {"Ans/2x", "(Ans / (2 * x))"},
        {"x/-2a", "(x / (-(2 * a)))"},
        // ... and what is after a letter, but not a ( or a function after a number
        {"1/x(x+1)(x+2)", "(1 / ((x * (x + 1)) * (x + 2)))"},
        {"1/xln(x)", "(1 / (x * ln(x)))"},
        {"1/sin(x)cos(x)", "(1 / (sin(x) * cos(x)))"},
        {"n/2(a+b)", "((n / 2) * (a + b))"},
        {"x/3^2(a+b)", "((x / (3 ^ 2)) * (a + b))"},
        {"x^2/2ln(x)", "(((x ^ 2) / 2) * ln(x))"},
        // Letters after the power of e, of a number and of parentheses are in the exponent
        {"e^2x+1", "((e ^ (2 * x)) + 1)"},
        {"e^-2x", "(e ^ (-(2 * x)))"},
        {"e^2x^2", "(e ^ (2 * (x ^ 2)))"},
        {"2^3x", "(2 ^ (3 * x))"},
        {"(1+r/12)^12t", "((1 + (r / 12)) ^ (12 * t))"},
        {"1/e^2x", "(1 / (e ^ (2 * x)))"},
        // ... but not after other powers, and never a ( or a function, or another power of e
        {"x^2y", "((x ^ 2) * y)"},
        {"pi r^2h", "((pi * (r ^ 2)) * h)"},
        {"f(x)^2y", "((f(x) ^ 2) * y)"},
        {"|x|^2y", "((abs(x) ^ 2) * y)"},
        {"e^xsin(x)", "((e ^ x) * sin(x))"},
        {"2^3(4+x)", "((2 ^ 3) * (4 + x))"},
        {"2^3e^x", "((2 ^ 3) * (e ^ x))"},
        // The power of 10 of a number such as 3·10^8 ends where the number ends
        {"3*10^8t", "((3 * (10 ^ 8)) * t)"},
        {"3*10^-8t", "((3 * (10 ^ (-8))) * t)"},
        {"10^2x", "(10 ^ (2 * x))"},
        {"3*10^xt", "(3 * (10 ^ (x * t)))"},
        // A root takes everything up to the next function or root
        {"√2x", "sqrt((2 * x))"},
        {"sqrt 2x", "sqrt((2 * x))"},
        {"∛2x", "cbrt((2 * x))"},
        {"√2x+1", "(sqrt((2 * x)) + 1)"},
        {"√2(x+1)", "sqrt((2 * (x + 1)))"},
        {"√2√3", "(sqrt(2) * sqrt(3))"},
        {"√2sin(x)", "(sqrt(2) * sin(x))"},
        {"√x^2", "sqrt((x ^ 2))"},
        // Parentheses around all of it, or a space, say where it ends
        {"1/(2x)", "(1 / (2 * x))"},
        {"1/(x+1)y", "((1 / (x + 1)) * y)"},
        {"e^(2)x", "((e ^ 2) * x)"},
        {"e²x", "((e ^ 2) * x)"},
        {"√(2)x", "(sqrt(2) * x)"},
        {"√(x)^2", "(sqrt(x) ^ 2)"},
        {"(x+1)/2 a", "(((x + 1) / 2) * a)"},
        {"e^2 x", "((e ^ 2) * x)"},
        {"√2 x", "(sqrt(2) * x)"},
        {"sqrt 2 x", "(sqrt(2) * x)"},
        {"1 / x (x+1)", "((1 / x) * (x + 1))"},
        // The dx of an integral belongs to nothing
        {"∫(1/xdx, 1, 2)", "∫((1 / x) dx, 1, 2)"},
        {"∫(e^2xdx, 0, 1)", "∫((e ^ (2 * x)) dx, 0, 1)"},
        {"∫(1/2tdt, 0, 1)", "∫(((1 / 2) * t) dt, 0, 1)"},
        // A function takes the digits right after its name, and what comes then
        {"sin2x", "sin((2 * x))"},
        {"sin2xcos3x", "(sin((2 * x)) * cos((3 * x)))"},
        {"sin2.5x", "sin((2.5 * x))"},
        {"sin2w", "sin((2 * w))"},  // nothing defines w
        {"xln2", "(x * ln(2))"},
        {"sqrt2", "sqrt(2)"},
        {"sqrt2(x+1)", "sqrt((2 * (x + 1)))"},
        {"sin 2√x", "sin((2 * sqrt(x)))"},
        {"sin 2sqrt(x)", "sin((2 * sqrt(x)))"},
        {"1/sin 2x", "(1 / sin((2 * x)))"},
        // Names from other calculators
        {"arcsin(x)", "asin(x)"},
        {"arccos x", "acos(x)"},
        {"xarctan(x)", "(x * atan(x))"},
        {"lg(x)", "log(x)"},  // as many textbooks write it
        {"log2(8)", "problem: log2 cannot be used yet"},
        {"log10(x)", "problem: log always has the base 10"},
        {"sin2(x)", "problem: Write sin(2x) or sin(x)^2"},
        {"fnInt(x^2,x,0,1)", "problem: An integral is written with int or ∫"},
        {"nDeriv(x^2,x,3)", "problem: For a derivative, write f(x) = x^2, then f'(3)"},
        {"solve(x^2-2,x,1)", "problem: To solve an equation, write it on a line, as in x^2 = 2"},
    };
    for (const Example& example : examples) {
        INFO("text: " << example.text);
        CHECK(read(example.text) == example.meaning);
    }
    // A name that a line defines is that name
    CHECK(read("sin2x", {.variables = {"sin2x"}}) == "sin2x");
    CHECK(read("log2(8)", {.functions = {"log2"}}) == "log2(8)");
}

TEST_CASE("Typing: signs that a Mac's keyboard and Word write") {
    struct Example {
        std::string_view text, meaning;
    };
    const Example examples[] = {
        // ⌥M and ⌥J type signs that look like Greek letters, and some fonts have other shapes
        {"µ*9.8", "(μ * 9.8)"},
        {"µ_k", "μ_k"},
        {"∆^2", "(Δ ^ 2)"},
        {"5\u2126", "(5 * Ω)"},
        {"2ϕ+ϵ", "((2 * φ) + ε)"},
        // Word makes one character of 1/2
        {"½x^2", "((1 / 2) * (x ^ 2))"},
        {"½ m v²", "(((1 / 2) * m) * (v ^ 2))"},
        {"1/½", "(1 / (1 / 2))"},
        {"9^½", "(9 ^ (1 / 2))"},
        {"⅔x", "((2 / 3) * x)"},
        {"2½", "(2 + (1 / 2))"},
        {"12¾x", "((12 + (3 / 4)) * x)"},
        {"x½", "(x * (1 / 2))"},
    };
    for (const Example& example : examples) {
        INFO("text: " << example.text);
        CHECK(read(example.text) == example.meaning);
    }
    // It is one letter, whichever way it was typed
    const Sheet sheet({"µ = 0.3", "10μ", "∆T = 15", "2ΔT"}, expr::AngleMode::Radians);
    CHECK(sheet.lines()[1].result_text == "3");
    CHECK(sheet.lines()[3].result_text == "30");
}

TEST_CASE("Typing: degrees") {
    CHECK(read("sin(30°)") == "sin((30°))");
    CHECK(read("sin 30°") == "sin((30°))");
    CHECK(read("-30°") == "(-(30°))");
    CHECK(read("2x°") == "(2 * (x°))");
    CHECK(read("(90-x)°") == "((90 - x)°)");
    CHECK(read("30º") == "(30°)");  // what the keys next to ° give on a Mac
    CHECK(read("30˚") == "(30°)");
    CHECK(read("°") == "problem: A ° goes after a number, as in sin(30°)");
    // Where angles are in degrees, it changes nothing
    CHECK(read("sin(30°)", {.angle_mode = expr::AngleMode::Degrees}) == "sin(30)");

    // The sine of an angle is the same in radians and in degrees, to the last digit
    std::vector<std::string> texts;
    for (int angle = -900; angle <= 900; angle += 15) {
        for (const std::string_view function : {"sin", "cos", "tan"}) {
            texts.push_back(std::format("{}({}°)", function, angle));
        }
    }
    const Sheet radians(texts, expr::AngleMode::Radians);
    const Sheet degrees(texts, expr::AngleMode::Degrees);
    for (std::size_t i = 0; i < texts.size(); ++i) {
        INFO("text: " << texts[i]);
        CHECK(radians.lines()[i].value == degrees.lines()[i].value);
        CHECK(radians.lines()[i].result_text == degrees.lines()[i].result_text);
        CHECK(radians.lines()[i].problem.message == degrees.lines()[i].problem.message);
    }

    const auto results = [](const std::vector<std::string>& lines, expr::AngleMode angle_mode) {
        std::vector<std::string> all;
        const Sheet sheet(lines, angle_mode);
        for (const Line& line : sheet.lines()) {
            all.push_back(line.problem.message.empty() ? line.result_text : line.problem.message);
        }
        return all;
    };
    const std::vector<std::string> lines{"30°", "a = 35°", "sin(x°) = 1/2",
                                         "sin(x) = 1/2, 0 ≤ x ≤ 360°"};
    CHECK(results(lines, expr::AngleMode::Radians) ==
          std::vector<std::string>{"π/6 ≈ 0.5235987756", "7π/36 ≈ 0.6108652382",
                                   "x = 30 + 360k; x = 150 + 360k; k ∈ ℤ",
                                   "x = π/6 ≈ 0.5235987756; x = 5π/6 ≈ 2.617993878"});
    CHECK(results(lines, expr::AngleMode::Degrees) ==
          std::vector<std::string>{"30", "35", "x = 30 + 360k; x = 150 + 360k; k ∈ ℤ",
                                   "x = 30; x = 150"});
    // The derivative of sin(x°) has the ° too, and reads back as the same
    const Sheet sheet({"f(x) = sin(2x°)", "f'(x)"}, expr::AngleMode::Radians);
    CHECK(sheet.lines()[1].result_text == "pi cos(2x°)/90");
}
