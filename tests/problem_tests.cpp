// Tests for what the Mac app says about a line that has no result: the message, the part of the
// line that is red, and what a button can write there to put it right. The rules are in
// docs/07-mac-app.md, section 3.

#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

#include "calc/sheet/problem.hpp"
#include "calc/sheet/sheet.hpp"

using namespace calc;
using sheet::Line;
using sheet::LineKind;
using sheet::Problem;
using sheet::Sheet;

namespace {

using Texts = std::vector<std::string>;

Line last_line(const Texts& texts) { return Sheet(texts, expr::AngleMode::Radians).lines().back(); }

// The message; a formula in it has spaces that do not break, which are plain ones here.
std::string message(const Line& line) {
    std::string text = line.problem.message;
    for (std::size_t at = 0; (at = text.find("\u00A0", at)) != std::string::npos;) {
        text.replace(at, 2, " ");
    }
    return text;
}

// The part of the line that is wrong, or "".
std::string wrong_part(const Line& line) {
    return line.text.substr(line.problem.from, line.problem.to - line.problem.from);
}

// The line after a click on the button of its message.
std::string corrected(const Line& line) {
    std::string text = line.text;
    return text.replace(line.problem.from, line.problem.to - line.problem.from,
                        line.problem.instead);
}

}  // namespace

TEST_CASE("Problem: why a calculation has no value, and which part is the reason") {
    struct Example {
        Texts lines;
        std::string_view message;
        std::string_view part;
    };
    const std::string_view too_large = "This is too large. Numbers go up to about 1.8·10^308";
    const Example examples[] = {
        {{"1/0"}, "Division by zero", "0"},
        {{"2 + 3/0 + 1"}, "Division by zero", "0"},
        {{"5/(2 - 2)"}, "Division by zero, because 2 − 2 is 0", "2 - 2"},
        {{"5 ÷ ( 2 − 2 )"}, "Division by zero, because 2 − 2 is 0", "2 − 2"},
        {{"a = 2.5", "1/(2a - 5) + 1"}, "Division by zero, because 2a − 5 is 0", "2a - 5"},
        {{"θ = 0", "1/θ"}, "Division by zero, because θ is 0", "θ"},
        {{"1/(1/0)"}, "Division by zero", "0"},
        {{"0^-2"}, "0 to a negative power is a division by zero", "0^-2"},
        {{"3(1 - 1)^-2"},
         "0 to a negative power is a division by zero, and 1 − 1 is 0",
         "(1 - 1)^-2"},
        // Such roots are complex numbers, but the numbers of a point are real.
        {{"(sqrt(-4), 1)"}, "A negative number has no real square root", "-4"},
        {{"(1, √(2 - 6))"}, "A negative number has no real square root, and 2 − 6 is −4", "2 - 6"},
        {{"((-4)^(1/2), 1)"},
         "An even root of a negative number is not a real number",
         "(-4)^(1/2)"},
        {{"(root(2 - 10, 4), 1)"},
         "An even root of a negative number is not a real number, and 2 − 10 is −8",
         "2 - 10"},
        {{"(2 - 10)^0.3"},
         "A negative number to this power is not a real number, and 2 − 10 is −8",
         "(2 - 10)^0.3"},
        {{"root(8, 2.5)"},
         "The second value of root has to be a whole number from 1, as in root(8, 3)",
         "2.5"},
        {{"n = 0", "root(8, n)"},
         "The second value of root has to be a whole number from 1, as in root(8, 3), but n is 0",
         "n"},
        {{"ln(0)"}, "ln needs a number greater than 0", "0"},
        {{"log(2 - 5)"}, "log needs a number greater than 0, but 2 − 5 is −3", "2 - 5"},
        {{"asin(2)"}, "asin needs a number from −1 to 1", "2"},
        {{"acos(3/2)"}, "acos needs a number from −1 to 1, but 3/2 is 1.5", "3/2"},
        {{"tan(pi/2)"}, "tan has no value at π/2", "pi/2"},
        {{"tan(270°)"}, "tan has no value at 270°", "270°"},
        {{"10^400"}, too_large, "10^400"},
        {{"1 + e^(e^10)"}, too_large, "e^(e^10)"},
        // In a function of the sheet, the reason is in its line. Here it is the call.
        {{"f(x) = 1/x", "2 + f(0)^2"}, "f(0): Division by zero, because x is 0", "f(0)"},
        {{"f(x) = 1/x", "f'(1 - 1)"}, "f'(0): Division by zero, because x is 0", "f'(1 - 1)"},
        {{"f(x) = 1/x", "g(x) = f(x - 2)", "5g(2)"},
         "f(0): Division by zero, because x is 0",
         "g(2)"},
        {{"y = sqrt(x)", "[y(-1), 2]"},
         "y(−1): A negative number has no real square root, and x is −1",
         "y(-1)"},
        // The ends of an integral, and what it integrates. What it is itself has no digits to say.
        {{"∫(x^2, 0, 1/0)"}, "Division by zero", "0"},
        {{"∫(x + 1/0, 0, 1)"}, "Division by zero", "0"},
        {{"1/∫(x, 0, 0)"}, "Division by zero", "∫(x, 0, 0)"},
        // Equations, and their ranges
        {{"x + 1/(3 - 3) = 2"}, "Division by zero, because 3 − 3 is 0", "3 - 3"},
        {{"sin(x) = sqrt(-1)"}, "A negative number has no real square root", "-1"},
        {{"x^2 = 2, x > 1/0"}, "Division by zero", "0"},
    };
    for (const Example& example : examples) {
        INFO("line: " << example.lines.back());
        const Line line = last_line(example.lines);
        CHECK(line.kind == LineKind::Wrong);
        CHECK(message(line) == example.message);
        CHECK(wrong_part(line) == example.part);
        CHECK(line.problem.instead.empty());
    }
}

TEST_CASE("Problem: a curve that has no value for any x says why") {
    struct Example {
        Texts lines;
        std::string_view message;
        std::string_view part;
    };
    const Example examples[] = {
        {{"y = 1/0"}, "Division by zero", "0"},
        {{"f(x) = x^2 - 21/0"}, "Division by zero", "0"},
        {{"y = ln(1 - 1) x"}, "ln needs a number greater than 0, but 1 − 1 is 0", "1 - 1"},
        // Here it is not a part without x that has no value, but what is done with it.
        {{"y = x/0"}, "Division by zero", "0"},
        {{"y = (1/x)/(2 - 2)"}, "Division by zero, because 2 − 2 is 0", "2 - 2"},
        {{"y = root(x, 1.5)"},
         "The second value of root has to be a whole number from 1, as in root(8, 3)",
         "1.5"},
        {{"f(x) = x/0", "y = 2f(x + 1)"}, "f(x): Division by zero", "f(x + 1)"},
        {{"f(x) = sqrt(x)", "y = f(-1) x"},
         "f(−1): A negative number has no real square root, and x is −1",
         "f(-1)"},
    };
    for (const Example& example : examples) {
        INFO("line: " << example.lines.back());
        const Sheet sheet(example.lines, expr::AngleMode::Radians);
        const Line& line = sheet.lines().back();
        CHECK(line.has_curve());
        CHECK(message(line) == example.message);
        CHECK(wrong_part(line) == example.part);
        for (const double x : {-2.5, 0.0, 1.0}) {
            CHECK(std::isnan(sheet.value_at(example.lines.size() - 1, x)));
        }
    }
    // Others have a value for some x, or could have one.
    for (const std::string_view text : {"y = 1/x", "y = 0/x", "y = sqrt(x - 1000)", "y = ln(-x^2)",
                                        "y = x^(-1/2)", "f(x) = tan(x)", "y = root(x, 2)"}) {
        INFO("line: " << text);
        const Line line = last_line({std::string(text)});
        CHECK(line.has_curve());
        CHECK(line.problem.message.empty());
    }
}

TEST_CASE("Problem: the sign or the word that is wrong") {
    struct Example {
        std::string_view text;
        std::string_view part;
    };
    const Example examples[] = {
        {"2 + 3)", ")"},
        {"!5", "!"},
        {"1 # 2", "#"},
        {"1.2.3 + 4", "1.2.3"},
        {"2 + 1e999", "1e999"},
        {"y = x^2 = 4", "="},
        {"x < 3", "<"},
        {"2 ≥ x", "≥"},
        {"°", "°"},
        {"sin'(x)", "'"},
        {"5'", "'"},
        {"2floor(2.5)", "floor"},
        {"lim(sin(x)/x, x, 0)", "lim"},  // not l times im(…)
        {"root(8) + 1", "root(8)"},
        {"1 + root(8, 3, 2)", "root(8, 3, 2)"},
        {"e = 5", "e"},
        {"f(e) = 2e", "e"},
        {"x(t) = t", "x"},
        {"f(x, y) = x", "(x, y)"},
        {"(1, 2), (3, 4, 5)", "(3, 4, 5)"},
        {"(1, 2)(3, 4)", "(1, 2)(3, 4)"},
        {"x^2 + y^2 = 4", "y^2"},
        // Nothing can be pointed at.
        {"2 3", ""},
        {"= 2", ""},
        {"(x, 2)", ""},
    };
    for (const Example& example : examples) {
        INFO("line: " << example.text);
        const Line line = last_line({std::string(example.text)});
        CHECK(line.kind == LineKind::Wrong);
        CHECK_FALSE(line.problem.message.empty());
        CHECK(wrong_part(line) == example.part);
        CHECK(line.problem.instead.empty());
    }
    // Which = and which e
    CHECK(last_line({"y = x^2 = 4"}).problem.from == 8);
    CHECK(last_line({"f(e) = 2e"}).problem.from == 2);
}

TEST_CASE("Problem: what a button can write instead") {
    const Texts above{"a = 2", "f(x) = x^2", "y = x^3"};
    struct Example {
        std::string_view text;
        std::string_view message;
        std::string_view line;  // what it becomes
    };
    const Example examples[] = {
        // Numbers as they are written elsewhere
        {"1,000 + 5", "Write numbers without commas", "1000 + 5"},
        {"2 - 1,234,567.5", "Write numbers without commas", "2 - 1234567.5"},
        {"x^2 = 1,000", "Write numbers without commas", "x^2 = 1000"},
        {"x^2 = 1,000, x > 0", "Write numbers without commas", "x^2 = 1000, x > 0"},
        {"f(1,000)", "Write numbers without commas", "f(1000)"},
        {"log(1,000)", "Write numbers without commas", "log(1000)"},
        {"root(1,000, 3)", "Write numbers without commas", "root(1000, 3)"},
        {"(1,000)", "Write numbers without commas", "(1000)"},
        {"2,5", "Write a point, not a comma", "2.5"},
        {"sin(1,5) + 1", "Write a point, not a comma", "sin(1.5) + 1"},
        {"0,125x", "Write a point, not a comma", "0.125x"},
        {"15%", "% cannot be used yet", "0.15"},
        {"20*8.25 %", "% cannot be used yet", "20*0.0825"},
        {"(120% + 1)", "% cannot be used yet", "(1.2 + 1)"},
        {"200%", "% cannot be used yet", "2"},
        // Signs
        {"3:4", "A division is written with /", "3/4"},
        {"x == 2", "An equation has one =", "x = 2"},
        {"x ＝＝ 2", "An equation has one =", "x = 2"},
        // Lists
        {"1, 5", "A list is written in [ ]", "[1, 5]"},
        {"1,2,3", "A list is written in [ ]", "[1, 2, 3]"},
        {"2(1, 2, 3)", "A list is written in [ ]", "2[1, 2, 3]"},
        {"<1, 2, 3>*[4, 5, 6]", "A vector is written in [ ]", "[1, 2, 3]*[4, 5, 6]"},
        {"norm(<3, 4>)", "A vector is written in [ ]", "norm([3, 4])"},
        {"[1, 2] + (3, 4)",
         "A point has a line of its own, as in P = (2, 3). A vector is written in [ ]",
         "[1, 2] + [3, 4]"},
        {"(1,2)*[3,4]",
         "A point has a line of its own, as in P = (2, 3). A vector is written in [ ]",
         "[1, 2]*[3,4]"},
        {"2(-1,5)", "A point has a line of its own, as in P = (2, 3). A vector is written in [ ]",
         "2[-1, 5]"},
        {"2(1,5 + 2)", "Write a point, not a comma", "2(1.5 + 2)"},
        {"2(1,000)", "Write numbers without commas", "2(1000)"},
        {"[1 2, 3]", "Between 1 and 2 goes a comma", "[1, 2, 3]"},
        // Systems of equations
        {"2x + y = 5 and x - y = 1", "Write a comma, not and", "2x + y = 5, x - y = 1"},
        {"x + y = 1, y + z = 2, and x + z = 3", "Write a comma, not and",
         "x + y = 1, y + z = 2, x + z = 3"},
        {"x^2 = 4 and x > 0", "Write a comma, not and", "x^2 = 4, x > 0"},
        {"x^2 = 4, and 0 < x < 3", "Write a comma, not and", "x^2 = 4, 0 < x < 3"},
        {"{2x+y=5, x-y=1}", "Equations are written without brackets", "2x+y=5, x-y=1"},
        {"{ x + y = 5, x - y = 1", "Equations are written without brackets",
         "x + y = 5, x - y = 1"},
        {"[x^2 = 2]", "Equations are written without brackets", "x^2 = 2"},
        // What is in the app after {2x+y=5,x-y=1}: there, the = closes the bracket.
        {"[2x+y]=5,x-y=1]", "Equations are written without brackets", "2x+y=5,x-y=1"},
        {"[2x+y]=5", "Equations are written without brackets", "2x+y=5"},
        // Functions of other calculators and of textbooks
        {"log(8, 2)", "log always has the base 10", "ln(8)/ln(2)"},
        {"3log(8, a)", "log always has the base 10", "3(ln(8)/ln(a))"},
        {"log2(x + 1) + 1", "log2 cannot be used yet", "ln(x + 1)/ln(2) + 1"},
        {"log10(100)", "log always has the base 10", "log(100)"},
        {"y = sec(2x)", "sec cannot be used yet", "y = 1/cos(2x)"},
        {"cot x", "cot cannot be used yet", "1/tan(x)"},
        {"2csc(x)^2", "csc cannot be used yet", "2(1/sin(x))^2"},
        {"y = sec^2(x)", "sec cannot be used yet", "y = 1/cos(x)^2"},
        {"3sec²2x + 1", "sec cannot be used yet", "3(1/cos(2x)^2) + 1"},
        {"sec 2x tan(2x)", "sec cannot be used yet", "(1/cos(2x)) tan(2x)"},
        {"tg(1)^2", "tg cannot be used yet", "tan(1)^2"},
        {"IQR([3, 5, 8])", "IQR cannot be used yet", "Q3([3, 5, 8]) - Q1([3, 5, 8])"},
        {"1 + IQR([3, 5])/2", "IQR cannot be used yet", "1 + (Q3([3, 5]) - Q1([3, 5]))/2"},
        {"5 - range([3, 5])", "range cannot be used yet", "5 - (max([3, 5]) - min([3, 5]))"},
        {"2cis(60°)", "cis cannot be used yet", "2(cos(60°) + i sin(60°))"},
        {"cis^2(pi)", "cis cannot be used yet", "(cos(pi) + i sin(pi))^2"},
        {"fnInt(x^2, x, 0, 1)", "An integral is written with int or ∫", "int(x^2, x, 0, 1)"},
        {"derivative(x^2)", "A derivative is written with a '", "(x^2)'"},
        {"d/dx x^2", "A derivative is written with a '", "(x^2)'"},
        {"d/dx (x^2 + 1) + 3", "A derivative is written with a '", "(x^2 + 1)' + 3"},
        {"dy/dx + 1", "The derivative of y is written y'", "y' + 1"},
        // Names
        {" g = x^2", "For a function, write g(x) = …", " g(x) = x^2"},
        {"2x2 + 1", "x2 is not defined", "2x^2 + 1"},
    };
    for (const Example& example : examples) {
        INFO("line: " << example.text);
        Texts texts = above;
        texts.emplace_back(example.text);
        const Line line = last_line(texts);
        CHECK((line.kind == LineKind::Wrong || line.kind == LineKind::Unfinished));
        CHECK(message(line) == example.message);
        CHECK(corrected(line) == example.line);
        texts.back() = corrected(line);
        const Line after = last_line(texts);
        CHECK(after.problem.message.empty());
        CHECK((after.has_curve() || after.value || after.complex || after.list ||
               after.kind == LineKind::Equation));
    }
    // 5 % 2 is not 0.05 · 2. A name that is defined is no function of another calculator.
    CHECK(last_line({"5 % 2"}).problem.instead.empty());
    CHECK(last_line({"sec = 60", "2sec"}).value == 120);
    CHECK(last_line({"sec - 1"}).missing == Texts{"sec"});
    CHECK(last_line({"sec^2 - 1"}).missing == Texts{"sec"});
    CHECK(last_line({"d = 3", "d/6"}).value == 0.5);
    CHECK(last_line({"max = 2", "3max"}).value == 6);
    CHECK(last_line({"Q1(t) = 2t", "Q1(3)"}).value == 6);
    CHECK(last_line({"lg 100"}).value == 2);  // lg is log
}

TEST_CASE("Problem: functions of t, sequences and sums over n") {
    struct Example {
        Texts lines;  // the last one is looked at
        std::string_view message;
        std::string_view corrected;
        std::string_view then;  // its result after that
    };
    const std::string ball = "h(t) = 24t - 4.9t^2";
    const std::string sequence = "a(n) = 3 + 4(n - 1)";
    const Example examples[] = {
        {{ball, "v = h'(t)"}, "For a function, write v(t) = …", "v(t) = h'(t)", "24 - 9.8t"},
        {{ball, "v_1 = 2h(t)"}, "For a function, write v1(t) = …", "v1(t) = 2h(t)", ""},
        {{"a_n = 3 + 4(n - 1)"}, "For a function, write a(n) = …", "a(n) = 3 + 4(n - 1)", ""},
        {{"theta_n = 2n"}, "For a function, write θ(n) = …", "theta(n) = 2n", ""},
        {{sequence, "a_10"}, "a10 is not defined", "a(10)", "39"},
        {{sequence, "a2 - a_1"}, "a2 and a1 are not defined", "a2 - a_1", ""},
        {{sequence, "n = 5", "a_n/2"}, "a_n is not defined", "a(n)/2", "19/2 = 9.5"},
        {{"sum(n^2, n, 1, 10)"},
         "For a sum over n from 1 to 10, use a list",
         "sum([1...10]^2)",
         "385"},
        {{"n = 3", "1 + sum(n(n+1), n, 1, 5)"},
         "For a sum over n from 1 to 5, use a list",
         "1 + sum([1...5] ([1...5] + 1))",
         "71"},
        {{"sum(x^2, x, 1, 5)"}, "For a sum over x from 1 to 5, use a list", "sum([1...5]^2)", "55"},
        {{"sum(seq(2k + 1, k, 0, 9))"}, "seq cannot be used yet", "sum(2[0...9] + 1)", "100"},
    };
    for (const Example& example : examples) {
        INFO("line: " << example.lines.back());
        Texts texts = example.lines;
        const Line line = last_line(texts);
        CHECK(message(line) == example.message);
        CHECK(corrected(line) == example.corrected);
        texts.back() = corrected(line);
        const Line after = last_line(texts);
        CHECK(after.result_text == example.then);
        CHECK((after.kind == LineKind::Function) == corrected(line).contains(") = "));
    }
    CHECK(last_line({ball, "v = h'(t)"}).missing == Texts{"t"});  // it can also get a value
    // The v0 of h is not the v(0) of its derivative, and the name a can have another meaning.
    CHECK(last_line({"v(t) = h'(t)", "h(t) = v0 t"}).problem.instead.empty());
    CHECK(last_line({"a = 3", "a_n = 4(n - 1)"}).problem.instead.empty());
    CHECK(last_line({"y_n = 4(n - 1)"}).problem.instead.empty());
    CHECK(last_line({"e_n = 4(n - 1)"}).problem.instead.empty());
    CHECK(last_line({"sum(3, 5, 8, 9)"}).value == 25);
    CHECK(last_line({"v(t) = 2t", "v0 = 3", "v0"}).value == 3);
}

TEST_CASE("Problem: what is missing can wait until the line is left") {
    for (const std::string_view text :
         {"2 +", "(2 +", "y =", "a =", "f(x) =", "sin", "root", "2^", "1/", "√", "(", "|",
          "root(8,", "∫", "∫(x^2, 0", "2 + .", "x^2 = 2,", "x^2 = 2, x >"}) {
        INFO("line: " << text);
        const Line line = last_line({std::string(text)});
        CHECK(line.kind == LineKind::Unfinished);
        CHECK(line.problem.can_wait);
        CHECK_FALSE(line.problem.message.empty());
    }
    // No key that is typed next helps with these.
    for (const std::string_view text :
         {"1/0", "2 3", "2a", "f(2)", "x2", "*2", "1,000", "y'", "s(t) = x", "2)"}) {
        INFO("line: " << text);
        const Line line = last_line({std::string(text)});
        CHECK_FALSE(line.problem.can_wait);
        CHECK_FALSE(line.problem.message.empty());
    }
}
