// Tests for counting, as in 5! and 10 nCr 3, and for the functions of a TI-84 for distributions, in
// the sheet of the Mac app (step 23). The rules are in docs/07-mac-app.md, section 3. The numbers
// were calculated exactly, with fractions of whole numbers, or with an integral of 40 digits.

#include <catch2/catch_test_macros.hpp>
#include <string>
#include <string_view>
#include <vector>

#include "calc/expr/trig.hpp"
#include "calc/sheet/formula.hpp"
#include "calc/sheet/sheet.hpp"

using namespace calc;
using sheet::Line;
using sheet::Sheet;

namespace {

Line line_of(std::string_view text) {
    return Sheet({std::string(text)}, expr::AngleMode::Radians).lines()[0];
}

struct Example {
    std::string_view text;
    std::string_view latex;
    std::string_view result;
};

void check(const Example& example) {
    INFO(example.text);
    const Line line = line_of(example.text);
    REQUIRE(line.formula);
    CHECK(latex(*line.formula) == example.latex);
    CHECK(line.result_text == example.result);
}

// What is wrong with the line, and [the part that is to blame].
std::string problem_of(std::string_view text) {
    const Line line = line_of(text);
    const sheet::Problem& problem = line.problem;
    return problem.message + " [" + line.text.substr(problem.from, problem.to - problem.from) + "]";
}

}  // namespace

TEST_CASE("Special: factorials") {
    const Example examples[] = {
        {"5!", "5!", "120"},
        {"0!", "0!", "1"},
        {"170!", "170!", "7.257415615e306"},
        {"(3!)!", "(3!)!", "720"},
        {"5!/3!", "\\frac{5!}{3!}", "20"},
        // It comes before a power and a minus.
        {"2^3!", "2^{3!}", "64"},
        {"-3!", "-3!", "-6"},
        {"3!^2", "(3!)^{2}", "36"},
        {"5! 2", "5! \\cdot 2", "240"},
        {"1/3!", "\\frac{1}{3!}", "1/6 ≈ 0.1666666667"},
        {"(0.1 * 3 * 10)!", "(0.1 \\cdot 3 \\cdot 10)!", "6"},  // 3.0000000000000004
    };
    for (const Example& example : examples) check(example);
    CHECK(line_of("-3!").value == -6);

    CHECK(problem_of("171!") ==
          "Factorials go up to 170!, because numbers go up to about 1.8·10^308 [171!]");
    CHECK(problem_of("2.5!") == "A factorial needs a whole number from 0 on [2.5]");
    CHECK(problem_of("(-1)!") == "A factorial needs a whole number from 0 on [-1]");
    CHECK(problem_of("3!!") == "For the factorial of a factorial, write (3!)! [!!]");
    CHECK(problem_of("!5") == "A ! goes after a number, as in 5! [!]");
}

TEST_CASE("Special: nCr and nPr") {
    const Example examples[] = {
        {"10 nCr 3", "\\binom{10}{3}", "120"},
        {"10nCr3", "\\binom{10}{3}", "120"},
        {"10C3", "\\binom{10}{3}", "120"},
        {"nCr(10, 3)", "\\binom{10}{3}", "120"},
        {"10 nPr 3", "{}_{10}P_{3}", "720"},
        {"10P3", "{}_{10}P_{3}", "720"},
        {"nPr(10, 3)", "{}_{10}P_{3}", "720"},
        {"52 nCr 5", "\\binom{52}{5}", "2598960"},
        {"3 nCr 10", "\\binom{3}{10}", "0"},
        {"1029 nCr 514", "\\binom{1029}{514}", "1.429820686e308"},
        {"10 nCr 3 + 1", "\\binom{10}{3} + 1", "121"},
        {"1/10 nCr 3", "\\frac{1}{\\binom{10}{3}}", "1/120 ≈ 0.008333333333"},
        {"10 nCr 3^2", "\\binom{10}{3^{2}}", "10"},
        {"(10 nCr 3)^2", "\\binom{10}{3}^{2}", "14400"},
        {"2 nPr(10, 3)", "2 \\cdot {}_{10}P_{3}", "1440"},
        {"sqrt 10 nCr 3", "\\sqrt{\\binom{10}{3}}", "2√30 ≈ 10.95445115"},
    };
    for (const Example& example : examples) check(example);

    CHECK(problem_of("2.5 nCr 1") == "nCr needs whole numbers from 0 on, as in nCr(10, 3) [2.5]");
    CHECK(problem_of("1030 nCr 515") ==
          "This is too large. Numbers go up to about 1.8·10^308 [1030 nCr 515]");
    CHECK(problem_of("nCr(10)") == "nCr takes 2 values, as in nCr(10, 3) [nCr(10)]");

    // C3 and C are what the sheet says they are.
    const Sheet sheet({"C3 = 5", "10C3", "10 nCr 3"}, expr::AngleMode::Radians);
    CHECK(sheet.lines()[1].result_text == "50");
    CHECK(sheet.lines()[2].result_text == "120");
    // Without a number before them, C1 and P2 are names, as of capacitors and pressures.
    for (const std::string_view line : {"1/C1 + 1/C2", "2 + C1", "2*C1", "(C1)", "-C1", "x^C1"}) {
        const std::string problem = problem_of(line);
        CHECK(
            (problem.starts_with("C1 is not defined") || problem.starts_with("C1 and C2 are not")));
    }
    CHECK(Sheet({"C1 = 2", "C2 = 3", "1/C1 + 1/C2"}, expr::AngleMode::Radians)
              .lines()[2]
              .result_text == "5/6 ≈ 0.8333333333");
}

TEST_CASE("Special: the functions of a TI-84 for distributions") {
    struct Value {
        std::string_view text;
        std::string_view result;
    };
    const Value values[] = {
        {"normalcdf(85, 115, 100, 15)", "0.6826894921"},
        {"normalcdf(-1E99, 115, 100, 15)", "0.8413447461"},
        {"normalcdf(-1, 1)", "0.6826894921"},
        {"normalcdf(1, 2, 3)", "0.135905122"},
        {"normalcdf(115, 85, 100, 15)", "-0.6826894921"},
        {"normalpdf(110, 100, 15)", "0.0212965337"},
        {"normalpdf(0)", "0.3989422804"},
        {"invNorm(0.95, 100, 15)", "124.6728044"},
        {"invNorm(0.975)", "1.959963985"},
        {"binompdf(10, 1/4, 3)", "0.2502822876"},
        {"binomcdf(10, 1/4, 3)", "0.7758750916"},
        {"invBinom(0.9, 10, 1/4)", "4"},
        {"poissonpdf(4, 3)", "0.1953668148"},
        {"poissoncdf(4, 3)", "0.4334701204"},
        {"geometpdf(1/6, 3)", "25/216 ≈ 0.1157407407"},
        {"geometcdf(1/6, 3)", "91/216 ≈ 0.4212962963"},
        {"tcdf(-2, 2, 9)", "0.9234471762"},
        {"tpdf(1.5, 9)", "0.1271512789"},
        {"invT(0.975, 9)", "2.262157163"},
        {"chi2cdf(0, 7.814727903, 3)", "0.95"},
        {"chi2pdf(5, 3)", "0.07322491281"},
        {"invChi2(0.95, 3)", "7.814727903"},
        {"Fcdf(0, 2, 3, 12)", "0.8321684436"},
        {"Fpdf(2, 3, 12)", "0.148643935"},
        {"invF(0.95, 3, 12)", "3.490294819"},
        {"NORMALCDF(-1, 1)", "0.6826894921"},
    };
    for (const Value& value : values) {
        INFO(value.text);
        CHECK(line_of(value.text).result_text == value.result);
    }

    CHECK(problem_of("normalcdf(1)") ==
          "normalcdf takes 2 to 4 values, as in normalcdf(85, 115, 100, 15) [normalcdf(1)]");
    CHECK(problem_of("binompdf(10, 1/4)") ==
          "binompdf takes 3 values, as in binompdf(10, 1/4, 3) [binompdf(10, 1/4)]");
    CHECK(problem_of("Fcdf(0, 2)") == "Fcdf takes 4 values, as in Fcdf(0, 2, 3, 12) [Fcdf(0, 2)]");
    CHECK(problem_of("normalcdf(85, 115, 100, -15)") ==
          "The standard deviation has to be greater than 0 [-15]");
    CHECK(problem_of("binompdf(2.5, 1/4, 3)") ==
          "The number of tries has to be a whole number from 1 to 10^9 [2.5]");
    CHECK(problem_of("invNorm(1.5)") == "invNorm needs a probability from 0 to 1 [1.5]");
    CHECK(problem_of("invNorm(1)") == "For a probability of 1, invNorm is infinite [1]");
}
