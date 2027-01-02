// Tests for what a line gives to homework in another program: text, rounded numbers, LaTeX, and
// MathML for Word (step 24; docs/07-mac-app.md, section 3).

#include <catch2/catch_test_macros.hpp>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "calc/expr/trig.hpp"
#include "calc/sheet/copied.hpp"
#include "calc/sheet/formula.hpp"
#include "calc/sheet/sheet.hpp"
#include "calc/sheet/table.hpp"
#include "calc/sheet/typed.hpp"
#include "table_maker.hpp"

using namespace calc;
using sheet::Line;
using sheet::Sheet;

namespace {

using Texts = std::vector<std::string>;

sheet::TypedRow typed(const Sheet& all, std::size_t i) {
    const Line& line = all.lines()[i];
    return sheet::read_typed(line.text, all.names(i), line.parameter);
}

// The last line with its result, as LaTeX
std::string whole(const Texts& texts, expr::AngleMode mode = expr::AngleMode::Radians) {
    const Sheet all(texts, mode);
    const std::size_t last = texts.size() - 1;
    const auto formula = sheet::whole_line(all.lines()[last], typed(all, last));
    return formula ? sheet::latex(*formula) : "nothing";
}

Texts copies(const Texts& texts, expr::AngleMode mode = expr::AngleMode::Radians) {
    return sheet::copied_texts(Sheet(texts, mode).lines().back());
}

sheet::Formula formula_of_text(std::string_view text) {
    return sheet::formula_of(sheet::read_typed(std::string(text), {})).value_or(sheet::Formula{});
}

}  // namespace

TEST_CASE("Copying: the result as text") {
    struct Example {
        Texts lines;
        Texts copies;
    };
    const Example examples[] = {
        {{"0.17*86"}, {"14.62"}},
        {{"1/3"}, {"0.3333333333"}},
        // The decimal is seen last. Then the exact number.
        {{"sqrt(18)"}, {"4.242640687", "3√2"}},
        {{"stdev([3, 5, 8, 13])"}, {"4.34932945", "√681/6"}},
        {{"a = 3", "b = a/7"}, {"0.4285714286", "3/7"}},
        {{"2^100"}, {"1.2676506e30"}},
        {{"e^(i pi/3)"}, {"0.5 + 0.8660254038i", "1/2 + √3/2 i"}},
        {{"f(x) = x^2 - 4", "f'(x)"}, {"2x"}},
        {{"L = [3, 5, 8]", "L/3"}, {"[1, 1.666666667, 2.666666667]", "[1, 5/3, 8/3]"}},
        // A matrix of fractions does not show its decimals.
        {{"[2, 1; 1, -1]^-1"},
         {"[1/3, 1/3; 1/3, -2/3]", "[0.3333333333, 0.3333333333; 0.3333333333, -0.6666666667]"}},
        {{"[pi, 1; 2, 3]"}, {"[3.141592654, 1; 2, 3]", "[π, 1; 2, 3]"}},
        // All solutions, first the decimals
        {{"x^2 = 2"}, {"-1.414213562, 1.414213562", "-√2, √2"}},
        {{"x^2 = 9"}, {"-3, 3"}},
        {{"x^3 = 8"}, {"2"}},
        {{"x^2 + 1 = 0"}, {"i, -i"}},
        {{"x^2 + x + 1 = 0"},
         {"-0.5 + 0.8660254038i, -0.5 - 0.8660254038i", "-1/2 + √3/2 i, -1/2 - √3/2 i"}},
        {{"4.9t^2 = 15 + 2t"}, {"-1.55741597, 1.965579235"}},
        {{"sin(x) = 1/2"}, {"x = π/6 + 2kπ, x = 5π/6 + 2kπ"}},
        // Two unknowns need their names.
        {{"2x + y = 5, x - y = 1"}, {"x = 2, y = 1"}},
        {{"2x + y = 5, x - 3y = 1"}, {"x = 2.285714286, y = 0.4285714286", "x = 16/7, y = 3/7"}},
        {{"X ~ N(m, s)", "P(X < 85) = 0.1, P(X > 115) = 0.2"}, {"m = 103.1080631, s = 14.1297967"}},
        {{"X ~ N(100, 15)", "P(X < q) = 0.95"}, {"124.6728044"}},
        {{"a = 3", "P = (a, a^2)"}, {"(3, 9)"}},
        {{"a = 3", "(1, 2), (3, 4), (5, a)"}, {"(1, 2), (3, 4), (5, 3)"}},
        // Nothing to copy but the line
        {{"a = 3"}, {}},
        {{"f(x) = x^2"}, {}},
        {{"2^10 = 1024"}, {}},
        {{"x + 1 = x"}, {}},
        {{"X ~ N(100, 15)"}, {}},
        {{"2 +"}, {}},
        {{"1/0"}, {}},
        {{""}, {}},
    };
    for (const Example& example : examples) {
        CAPTURE(example.lines);
        CHECK(copies(example.lines) == example.copies);
    }
    CHECK(copies({"asin(0.5)"}, expr::AngleMode::Radians) == Texts{"30°", "0.5235987756"});
    CHECK(copies({"asin(0.5)"}, expr::AngleMode::Degrees) == Texts{"30"});
}

TEST_CASE("Copying: one row of an equation") {
    const Sheet all({"x^2 = 2", "x^2 + x + 1 = 0"}, expr::AngleMode::Radians);
    const Line& square = all.lines()[0];
    CHECK(sheet::copied_texts(square.rows[0]) == Texts{"-1.414213562", "-√2"});
    CHECK(sheet::copied_texts(square.rows[1]) == Texts{"1.414213562", "√2"});
    const Line& complex = all.lines()[1];
    CHECK(sheet::copied_texts(complex.rows[0]).empty());  // No real solution
    CHECK(sheet::copied_texts(complex.rows[1]).size() == 2);
}

TEST_CASE("Copying: rounded numbers") {
    struct Example {
        std::string_view text;
        Texts rounded;
    };
    const Example examples[] = {
        {"4.34932945", {"4", "4.3", "4.35", "4.349", "4.3493"}},
        {"2.5", {"3", "2.5", "2.50", "2.500", "2.5000"}},  // 5 goes up
        {"-2.5", {"-3", "-2.5", "-2.50", "-2.500", "-2.5000"}},
        {"0.125", {"0.1", "0.13", "0.125", "0.1250", "0.12500"}},
        {"9.9996", {"10", "10.0", "10.00", "10.000", "9.9996"}},
        {"99.96", {"100", "100.0", "99.96", "99.960", "99.9600"}},
        {"1234.567", {"1235", "1234.6", "1234.57", "1234.567", "1234.5670"}},
        // Below 1 the places count from the first digit that is not 0.
        {"0.02275013195", {"0.02", "0.023", "0.0228", "0.02275", "0.022750"}},
        {"0.5", {"0.5", "0.50", "0.500", "0.5000", "0.50000"}},
        {"-0.0004567", {"-0.0005", "-0.00046", "-0.000457", "-0.0004567", "-0.00045670"}},
        {"0.96", {"1.0", "0.96", "0.960", "0.9600", "0.96000"}},
        // Very large and small ones, as they are written by hand
        {"1.2676506e30",
         {"1 × 10³⁰", "1.3 × 10³⁰", "1.27 × 10³⁰", "1.268 × 10³⁰", "1.2677 × 10³⁰"}},
        {"9.99e-12",
         {"1 × 10⁻¹¹", "1.0 × 10⁻¹¹", "9.99 × 10⁻¹²", "9.990 × 10⁻¹²", "9.9900 × 10⁻¹²"}},
        {"1e-7", {"1 × 10⁻⁷", "1.0 × 10⁻⁷", "1.00 × 10⁻⁷", "1.000 × 10⁻⁷", "1.0000 × 10⁻⁷"}},
        // All numbers of a text together
        {"-1.557379561, 1.965542827",
         {"-2, 2", "-1.6, 2.0", "-1.56, 1.97", "-1.557, 1.966", "-1.5574, 1.9655"}},
        {"[1, 1.666666667, 2.666666667]",
         {"[1, 2, 3]", "[1, 1.7, 2.7]", "[1, 1.67, 2.67]", "[1, 1.667, 2.667]",
          "[1, 1.6667, 2.6667]"}},
        {"0.5 + 0.8660254038i",
         {"0.5 + 0.9i", "0.50 + 0.87i", "0.500 + 0.866i", "0.5000 + 0.8660i",
          "0.50000 + 0.86603i"}},
        {"[0.02, 0.5]",
         {"[0.0, 0.5]", "[0.02, 0.50]", "[0.020, 0.500]", "[0.0200, 0.5000]",
          "[0.02000, 0.50000]"}},
        {"63.43494882°", {"63°", "63.4°", "63.43°", "63.435°", "63.4349°"}},
        {"v = 0.3071428571 + 1.932142857t",
         {"v = 0 + 2t", "v = 0.3 + 1.9t", "v = 0.31 + 1.93t", "v = 0.307 + 1.932t",
          "v = 0.3071 + 1.9321t"}},
        // No -0
        {"[-0.04, 2.5]",
         {"[0, 3]", "[0.0, 2.5]", "[-0.04, 2.50]", "[-0.040, 2.500]", "[-0.0400, 2.5000]"}},
        // The digits of a name are not a number, and e is not always a power of ten.
        {"x1 = 2.25", {"x1 = 2", "x1 = 2.3", "x1 = 2.25", "x1 = 2.250", "x1 = 2.2500"}},
        {"1.5e^(2t)", {"2e^(2t)", "1.5e^(2t)", "1.50e^(2t)", "1.500e^(2t)", "1.5000e^(2t)"}},
        // No decimals, nothing to round
        {"21", {}},
        {"√681/6", {}},
        {"30°", {}},
        {"2x", {}},
        {"x = 2, y = 1", {}},
        {"true", {}},
        {"", {}},
    };
    for (const Example& example : examples) {
        CAPTURE(example.text);
        CHECK(sheet::rounded_texts(example.text) == example.rounded);
    }
}

TEST_CASE("Copying: rounded columns of a table") {
    const auto rounded = [](const Texts& cells, std::size_t places) {
        return sheet::rounded_cells(cells, places);
    };
    CHECK(rounded({"0.3333333333", "12.5", "-2"}, 2) == Texts{"0.33", "12.50", "-2.00"});
    CHECK(rounded({"0.3333333333", "12.5", "-2"}, 0) == Texts{"0", "13", "-2"});
    // Not more decimals than there are
    CHECK(rounded({"0", "0.5", "1"}, 3) == Texts{"0.0", "0.5", "1.0"});
    CHECK(rounded({"1", "2", "3"}, 2) == Texts{"1", "2", "3"});
    // Words and empty cells stay, and so do powers of ten, which a spreadsheet reads
    CHECK(rounded({"Mars", "", "2.256", "1.23456e-7", "1/3"}, 2) ==
          Texts{"Mars", "", "2.26", "1.23e-7", "1/3"});
    CHECK(rounded({"-0.001", "9.999"}, 1) == Texts{"0.0", "10.0"});
    CHECK(rounded({"-", "-x", "2.5 m"}, 0) == Texts{"-", "-x", "2.5 m"});
    CHECK(rounded({}, 2).empty());
}

TEST_CASE("Copying: the whole line with its result") {
    struct Example {
        Texts lines;
        std::string_view latex;
    };
    const Example examples[] = {
        {{"0.17*86"}, "0.17 \\cdot 86 = 14.62"},
        {{"1/3"}, "\\frac{1}{3} \\approx 0.3333333333"},
        {{"stdev([3, 5, 8, 13])"},
         "\\operatorname{stdev}([3, 5, 8, 13]) = \\frac{\\sqrt{681}}{6} \\approx 4.34932945"},
        {{"1/2"}, "\\frac{1}{2} = 0.5"},
        {{"atan(2)"}, "\\operatorname{atan}(2) \\approx 1.107148718 \\approx 63.43494882^{\\circ}"},
        {{"sin 30°"}, "\\sin 30^{\\circ} = \\frac{1}{2} = 0.5"},
        {{"2^100"}, "2^{100} \\approx 1.2676506 \\times 10^{30}"},
        {{"a = 3"}, "a = 3"},
        {{"a = 3", "b = a/7"}, "b = \\frac{a}{7} = \\frac{3}{7} \\approx 0.4285714286"},
        // As it is typed and seen: with or without a point
        {{"a = 3", "b = 5", "a b"}, "ab = 15"},
        {{"a = 3", "b = 5", "a * b"}, "a \\cdot b = 15"},
        {{"radius = 2", "pi radius^2"}, "\\pi\\,\\mathit{radius}^{2} = 4\\pi \\approx 12.56637061"},
        {{"v0 = 3", "v_max = 2v0"}, "v_{\\mathit{max}} = 2v_{0} = 6"},
        {{"2.50 + 1"}, "2.50 + 1 = 3.5"},
        {{"6.02e23*2"}, "6.02 \\times 10^{23} \\cdot 2 = 1.204 \\times 10^{24}"},
        // It goes on from the result above
        {{"2 + 3", "*2"}, "\\operatorname{Ans} \\cdot 2 = 10"},
        {{"2 + 3", "/2"}, "\\frac{\\operatorname{Ans}}{2} = \\frac{5}{2} = 2.5"},
        {{"2 + 3", "^2"}, "\\operatorname{Ans}^{2} = 25"},
        // Powers of powers, and of what ends with a sign
        {{"(2^3)^2"}, "(2^{3})^{2} = 64"},
        {{"2^3^2"}, "2^{3^{2}} = 512"},
        {{"5!^2"}, "5!^{2} = 14400"},
        {{"30°^2"}, "{30^{\\circ}}^{2} \\approx 0.2741556778"},
        {{"f(x) = x^3", "f''(2)"}, "f''(2) = 12"},
        {{"sin(1)^2 + cos(1)^2"}, "\\sin(1)^{2} + \\cos(1)^{2} = 1"},
        {{"abs(3 + 4i)"}, "|3 + 4i| = 5"},
        {{"cbrt(27)"}, "\\sqrt[3]{27} = 3"},
        {{"10 nCr 3 * 2"}, "\\binom{10}{3} \\cdot 2 = 240"},
        {{"2(10 nCr 3)"}, "2\\binom{10}{3} = 240"},
        {{"10 nPr 3"}, "{}_{10}P_{3} = 720"},
        {{"∫(x^2, 0, 1)"}, "\\int_{0}^{1} x^{2}\\,dx = \\frac{1}{3} \\approx 0.3333333333"},
        {{"∫(t^2 dt, 0, 1)"}, "\\int_{0}^{1} t^{2}\\,dt = \\frac{1}{3} \\approx 0.3333333333"},
        {{"∫(x^2 - x, 0, 1)"},
         "\\int_{0}^{1} (x^{2} - x)\\,dx = -\\frac{1}{6} \\approx -0.1666666667"},
        {{"∫(-x + 1 dx, 0, 1)"}, "\\int_{0}^{1} (-x + 1)\\,dx = \\frac{1}{2} = 0.5"},
        {{"∫(-x, 0, 1)"}, "\\int_{0}^{1} -x\\,dx = -\\frac{1}{2} = -0.5"},
        {{"Δx = 5", "Δx/2"}, "\\frac{\\Delta x}{2} = \\frac{5}{2} = 2.5"},
        {{"L = [3, 5, 8]", "L/3"},
         "\\frac{L}{3} = \\left[ 1, \\frac{5}{3}, \\frac{8}{3} \\right] \\approx [1, 1.666666667, "
         "2.666666667]"},
        {{"[2, 1; 1, -1]^-1"},
         "\\begin{bmatrix}2 & 1 \\\\ 1 & -1\\end{bmatrix}^{-1} = \\begin{bmatrix}\\frac{1}{3} & "
         "\\frac{1}{3} \\\\ \\frac{1}{3} & -\\frac{2}{3}\\end{bmatrix}"},
        {{"P = (1, 1/3)"}, "P = \\left( 1, \\frac{1}{3} \\right) \\approx (1, 0.3333333333)"},
        // The solutions are below the equation.
        {{"x^2 = 2"},
         "\\begin{aligned}& x^{2} = 2 \\\\ & x = -\\sqrt{2} \\approx -1.414213562 \\\\ & x = "
         "\\sqrt{2} \\approx 1.414213562\\end{aligned}"},
        {{"2x + y = 5, x - y = 1"},
         "\\begin{aligned}& \\begin{cases}2x + y = 5 \\\\ x - y = 1\\end{cases} \\\\ & "
         "\\begin{cases}x = 2 \\\\ y = 1\\end{cases}\\end{aligned}"},
        {{"x + 1 = x"}, "\\begin{aligned}& x + 1 = x \\\\ & \\text{No solution}\\end{aligned}"},
        {{"2^10 = 1024"}, "2^{10} = 1024"},  // without "true"
        // It is its own result
        {{"5"}, "5"},
        {{"-5"}, "-5"},
        {{"3 + 4i"}, "3 + 4i"},
        {{"5.0"}, "5.0 = 5"},
        // No result
        {{"f(x) = x^2/2"}, "f(x) = \\frac{x^{2}}{2}"},
        {{"X ~ N(100, 15)"}, "X \\sim N(100, 15)"},
        {{"1/0"}, "\\frac{1}{0}"},
        // Nothing that could be set
        {{""}, "nothing"},
        {{"2^"}, "nothing"},
        {{"1/"}, "nothing"},
        {{"sqrt()"}, "nothing"},
        {{"2 $ 3"}, "nothing"},
    };
    for (const Example& example : examples) {
        CAPTURE(example.lines);
        CHECK(whole(example.lines) == example.latex);
    }
}

// What is copied as a formula is what was typed: as text it reads the same again.
TEST_CASE("Copying: a formula of a typed line says the same") {
    const Texts lines = {"a = 3",
                         "b = 5",
                         "v0 = 2",
                         "radius = 4",
                         "alpha = 30°",
                         "f(x) = x^2 - 4x + 1",
                         "L = [3, 5, 8, 13]",
                         "M = [2, 1; 1, -1]",
                         "2 + 3*4 - 5/2",
                         "(a + b)^2/(a - b)",
                         "-a^2 + (-a)^2",
                         "2 a b",
                         "2a * b",
                         "1/2 a",
                         "a/b/v0",
                         "2^3^2",
                         "2^(a + 1)",
                         "e^(-a^2/2)",
                         "sqrt(a^2 + b^2)",
                         "cbrt(27) + 1",
                         "sin(alpha)^2 + cos^2(alpha)",
                         "sin 30°",
                         "2 sin alpha cos alpha",
                         "abs(a - b)",
                         "log(100) + ln(e)",
                         "5! / 3!",
                         "f(2) + f'(2)",
                         "f(f(a))",
                         "max(a, b, 7)",
                         "pi radius^2",
                         "2 pi radius",
                         "mean(L) + L[2]",
                         "M^-1 * [1; 2]",
                         "M[1, 2]",
                         "det(M)",
                         "stdev([1, 2, 3])",
                         "x^2 - 5x + 6 = 0",
                         "2x + y = 5, x - y = 1",
                         "sin(x) = 1/2, 0 <= x <= 2pi",
                         "(1, 2), (3, a)",
                         "P = (a, b)",
                         "X ~ N(100, 15)",
                         "P(85 < X < 115)",
                         "X2 ~ B(10, 1/4)",
                         "P(X2 >= 3)",
                         "w = 3 + 4i",
                         "w^2 + conj(w)",
                         "abs(w)",
                         "y = 2x + 1",
                         "y'",
                         "x >= 2",
                         "2.50 + 1.",
                         "g(t) = 4.9t^2"};
    const Sheet all(lines, expr::AngleMode::Radians);
    for (std::size_t i = 0; i < lines.size(); ++i) {
        CAPTURE(lines[i]);
        const sheet::TypedRow row = typed(all, i);
        const std::optional<sheet::Formula> formula = sheet::formula_of(row);
        REQUIRE(formula);
        const std::string again = sheet::text_on_one_row(*formula);
        CAPTURE(again);
        CHECK(sheet::look_same(row,
                               sheet::read_typed(again, all.names(i), all.lines()[i].parameter)));
    }
}

TEST_CASE("Copying: MathML") {
    const auto math = [](std::string_view text) {
        std::string all = sheet::mathml(formula_of_text(text));
        const std::string start = "<math xmlns=\"http://www.w3.org/1998/Math/MathML\">";
        REQUIRE(all.starts_with(start));
        REQUIRE(all.ends_with("</math>"));
        return all.substr(start.size(), all.size() - start.size() - 7);
    };
    struct Example {
        std::string_view text;
        std::string_view mathml;
    };
    // Checked with mathml2omml.xsl, the converter in Word 16.118 (step 24).
    const Example examples[] = {
        {"2.5 + a", "<mn>2.5</mn><mo>+</mo><mi>a</mi>"},
        {"-1/2", "<mo>−</mo><mfrac><mn>1</mn><mn>2</mn></mfrac>"},
        {"(1 + 2)/3", "<mfrac><mrow><mn>1</mn><mo>+</mo><mn>2</mn></mrow><mn>3</mn></mfrac>"},
        {"2^-1", "<msup><mn>2</mn><mrow><mo>−</mo><mn>1</mn></mrow></msup>"},
        {"sqrt(2)", "<msqrt><mn>2</mn></msqrt>"},
        {"cbrt(8)", "<mroot><mn>8</mn><mn>3</mn></mroot>"},
        // With a group inside. Word takes the + for a comma without it.
        {"(1 + 2)", "<mrow><mo>(</mo><mrow><mn>1</mn><mo>+</mo><mn>2</mn></mrow><mo>)</mo></mrow>"},
        // A function and what it is taken of
        {"sin(x)",
         "<mrow><mi mathvariant=\"normal\">sin</mi><mo>\u2061</mo><mrow><mo>(</mo><mrow><mi>x</mi>"
         "</mrow><mo>)</mo></mrow></mrow>"},
        {"2 sin x + 1",
         "<mn>2</mn><mrow><mi mathvariant=\"normal\">sin</mi><mo>\u2061</mo><mi>x</mi></mrow><mo>+"
         "</mo><mn>1</mn>"},
        {"pi 30°", "<mi mathvariant=\"normal\">π</mi><mn>30</mn><mi mathvariant=\"normal\">°</mi>"},
        {"1 < 2", "<mn>1</mn><mo>&lt;</mo><mn>2</mn>"},
        {"10 nPr 3",
         "<mmultiscripts><mi>P</mi><mn>3</mn><none/><mprescripts/><mn>10</mn><none/>"
         "</mmultiscripts>"},
        {"[1, 2; 3, 4]",
         "<mrow><mo>[</mo><mtable><mtr><mtd><mn>1</mn></mtd><mtd><mn>2</mn></mtd></mtr><mtr><mtd>"
         "<mn>3</mn></mtd><mtd><mn>4</mn></mtd></mtr></mtable><mo>]</mo></mrow>"},
    };
    for (const Example& example : examples) {
        CAPTURE(example.text);
        CHECK(math(example.text) == example.mathml);
    }

    // An equation and its solutions begin at the same place on the left. So does a system, but not
    // one that is itself such a row.
    const auto count = [](std::string_view text, std::string_view part) {
        std::size_t found = 0;
        for (std::size_t at = text.find(part); at != std::string_view::npos;
             at = text.find(part, at + 1)) {
            ++found;
        }
        return found;
    };
    const auto of_line = [](const Texts& texts) {
        const Sheet all(texts, expr::AngleMode::Radians);
        return sheet::mathml(
            sheet::whole_line(all.lines()[0], typed(all, 0)).value_or(sheet::Formula{}));
    };
    const std::string square = of_line({"x^2 = 2"});
    CHECK(count(square, "<mtr><mtd><mrow><maligngroup/><malignmark/>") == 3);
    CHECK(count(square, "<malignmark/>") == 3);
    const std::string system = of_line({"2x + y = 5, x - y = 1"});
    CHECK(count(system, "<mo>{</mo><mtable") == 2);
    CHECK(count(system, "<mtr>") == 6);
    CHECK(count(system, "<malignmark/>") == 2);
}

TEST_CASE("Copying: LaTeX has no sign that it would take for a command") {
    using sheet::Formula;
    using sheet::FormulaKind;
    const auto text = [](std::string_view characters) {
        return sheet::latex(Formula{.kind = FormulaKind::Text, .text = std::string(characters)});
    };
    CHECK(text("50% of {a_b} & $3 #1") == "\\text{50\\% of \\{a\\_b\\} \\& \\$3 \\#1}");
    CHECK(text("a\\b") == "\\text{a\\textbackslash{}b}");
    const auto name = [](std::string_view characters) {
        return sheet::latex(Formula{.kind = FormulaKind::Name, .text = std::string(characters)});
    };
    CHECK(name("θ") == "\\theta");
    CHECK(name("x̄") == "\\bar{x}");
    CHECK(name("χ²") == "\\chi^{2}");
    CHECK(name("x") == "x");
    CHECK(name("height") == "\\mathit{height}");
    CHECK(name("Δt") == "\\Delta t");
    CHECK(name("Δspeed") == "\\Delta\\mathit{speed}");
    CHECK(name("ħ") == "\\hbar");
    CHECK(name("速度") == "\\text{速度}");
}
