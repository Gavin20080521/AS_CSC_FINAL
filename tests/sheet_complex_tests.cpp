// Complex numbers in the sheet of the Mac app: 3 + 4i, √-4, and the solutions of equations that are
// not real. The rules are in docs/07-mac-app.md, section 3, step 23. The numbers were calculated by
// other means (Python's cmath).

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <complex>
#include <cstddef>
#include <format>
#include <iterator>
#include <memory>
#include <random>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "calc/sheet/completion.hpp"
#include "calc/sheet/editor.hpp"
#include "calc/sheet/formula.hpp"
#include "calc/sheet/sheet.hpp"
#include "calc_sheet.h"
#include "seed.hpp"

namespace {

using calc::expr::AngleMode;
using calc::sheet::Complex;
using calc::sheet::Line;
using calc::sheet::LineKind;
using calc::sheet::PlacedTable;
using calc::sheet::Sheet;
using calc::sheet::TypedColumn;
using calc::sheet::TypedTable;
using Texts = std::vector<std::string>;
using Number = std::complex<double>;

Sheet sheet_of(const Texts& lines, AngleMode angle_mode = AngleMode::Radians) {
    return Sheet(lines, angle_mode);
}
Line last_line(const Texts& lines) { return sheet_of(lines).lines().back(); }

// With a plain space for each one that does not break
std::string with_spaces(std::string text) {
    constexpr std::string_view kNoBreak = "\u00A0";
    for (std::size_t at = 0; (at = text.find(kNoBreak, at)) != std::string::npos; ++at) {
        text.replace(at, kNoBreak.size(), " ");
    }
    return text;
}

// What the user sees of a line: its result; {its polar form}; what is wrong with it, and [the part
// in red] of it; (the note in gray below it); and <what its button says>.
std::string said(const Line& line) {
    std::string text = line.result_text;
    const auto add = [&text](const std::string& more) {
        if (!text.empty()) text += " ";
        text += more;
    };
    if (line.polar) add("{" + line.polar->text + "}");
    const auto& problem = line.problem;
    if (!problem.message.empty()) {
        add((line.kind == LineKind::Unfinished ? "unfinished: " : "wrong: ") + problem.message);
        if (problem.to > problem.from) {
            add("[" + line.text.substr(problem.from, problem.to - problem.from) + "]");
        }
    }
    if (line.note) add("(" + line.note->message + ")");
    if (!line.complex_button.empty()) add("<" + line.complex_button + ">");
    return with_spaces(std::move(text));
}

struct Case {
    std::string line;
    std::string expected;
};

// Checks what each line says below `above`, in a sheet of its own.
void check(const Texts& above, const std::vector<Case>& cases) {
    for (const Case& test : cases) {
        CAPTURE(test.line);
        Texts lines = above;
        lines.push_back(test.line);
        CHECK(said(last_line(lines)) == test.expected);
    }
}
void check(const std::vector<Case>& cases) { check({}, cases); }

// The value of a line, real or not.
Number value_of(const Line& line) {
    if (line.complex) return {line.complex->re, line.complex->im};
    return line.value.value_or(std::nan(""));
}
bool is_near(const Number& found, const Number& right, double digits = 1e-9) {
    return std::abs(found - right) <= digits * std::abs(right);
}

// The points of a line: "(3, 4) (3, -4)"
std::string points(const Line& line) {
    std::string text;
    for (const auto& [x, y] : line.points) {
        text += std::format("{}({:.10g}, {:.10g})", text.empty() ? "" : " ", x, y);
    }
    return text;
}

}  // namespace

TEST_CASE("Complex: a result is a + bi, exact where it can be, and in polar form") {
    check({
        {"(2 + 3i)(1 - i)", "5 + i {≈ √26 e^(0.1973955598i)}"},
        {"3 + 4i", "3 + 4i {≈ 5e^(0.927295218i)}"},
        {"i", "i {= e^(πi/2)}"},
        {"-i", "-i {= e^(-πi/2)}"},
        {"1/i", "-i {= e^(-πi/2)}"},
        {"i^2", "-1"},
        {"i^3 + 2", "2 - i {≈ √5 e^(-0.463647609i)}"},
        {"1 + i", "1 + i {= √2 e^(πi/4)}"},
        {"-1 + i", "-1 + i {= √2 e^(3πi/4)}"},
        {"-5 - 5i", "-5 - 5i {= 5√2 e^(-3πi/4)}"},
        {"-3 + 0i", "-3"},
        {"(1 + i)^8", "16"},
        {"(1 + 2i)/(3 - i)", "1/10 + 7/10 i = 0.1 + 0.7i {≈ √2/2 e^(1.428899272i)}"},
        {"1/(3 + 4i)", "3/25 - 4/25 i = 0.12 - 0.16i {≈ 1/5 e^(-0.927295218i)}"},
        {"(1 + 2i)/3", "1/3 + 2/3 i ≈ 0.3333333333 + 0.6666666667i {≈ √5/3 e^(1.107148718i)}"},
        // 0.12 is typed, so 3/25 is not said
        {"1/(3.0 + 4i)", "0.12 - 0.16i {≈ 0.2e^(-0.927295218i)}"},
        // Exact only if both parts are
        {"2 + sin(1) i", "2 + 0.8414709848i {≈ 2.169809535e^(0.3982530334i)}"},
        {"sqrt(i)", "√2/2 + √2/2 i ≈ 0.7071067812 + 0.7071067812i {= e^(πi/4)}"},
        {"2e^(i pi/3)", "1 + √3 i ≈ 1 + 1.732050808i {= 2e^(πi/3)}"},
        {"e^(i pi)", "-1"},
        {"e^(2i)", "-0.4161468365 + 0.9092974268i"},  // the line is the polar form itself
        {"2^i", "0.7692389014 + 0.6389612763i {≈ e^(0.6931471806i)}"},
        {"i^i", "0.2078795764"},
        {"ln(i)", "π/2 i ≈ 1.570796327i {= π/2 e^(πi/2)}"},
        {"sin(2i)", "3.626860408i {≈ 3.626860408e^(πi/2)}"},
        {"1.5e20 + i", "1.5e20 + i {≈ 1.5e20 e^(6.666666667e-21 i)}"},
        {"1e-20 i + 1", "1 + 1e-20 i {≈ e^(1e-20 i)}"},
        // Nothing but rounding
        {"e^(i pi/2)", "i {= e^(πi/2)}"},
        {"(sqrt(2) + sqrt(2) i)^2", "4i {= 4e^(πi/2)}"},
        // Without a value
        {"i/0", "wrong: Division by zero [0]"},
        {"0^i", "wrong: 0 to this power has no value [0^i]"},
        {"ln(0i)", "wrong: ln needs a number greater than 0 [0i]"},
        {"10^400 i", "wrong: This is too large. Numbers go up to about 1.8·10^308 [10^400]"},
    });
}

TEST_CASE("Complex: |z|, arg, conj, re and im") {
    check({
        {"abs(3 + 4i)", "5"},
        {"|1 + i|", "√2 ≈ 1.414213562"},
        {"arg(1 + i)", "π/4 ≈ 0.7853981634 = 45°"},
        {"arg(-3)", "π ≈ 3.141592654 = 180°"},
        {"arg(2)", "0"},
        {"arg(3 + 4i)", "0.927295218 ≈ 53.13010235°"},
        {"arg(0)", "wrong: 0 has no angle [0]"},
        {"conj(3 + 4i)", "3 - 4i {≈ 5e^(-0.927295218i)}"},
        {"re(3 + 4i)", "3"},
        {"im(3 + 4i)", "4"},
        // As a textbook or another calculator writes them
        {"Re(3 + 4i) + Im(3 + 4i)", "7"},
        {"real(2 + i)", "2"},
        {"imag(2 + i)", "1"},
        {"Arg(i)", "π/2 ≈ 1.570796327 = 90°"},
        {"angle(i)", "π/2 ≈ 1.570796327 = 90°"},
        {"Conj(2i)", "-2i {= 2e^(-πi/2)}"},
        {"conjugate(2i)", "-2i {= 2e^(-πi/2)}"},
        {"arg()", "unfinished: Fill in the empty box"},
        {"re(1, 2)", "wrong: re takes 1 value, as in re(3 + 4i) [re(1, 2)]"},
    });
    const Sheet degrees = sheet_of({"arg(1 + i)", "3e^(i pi/6)", "1 + i"}, AngleMode::Degrees);
    CHECK(degrees.uses_angles());
    CHECK(said(degrees.lines()[0]) == "45");
    // The angle of an e^ is always in radians.
    CHECK(said(degrees.lines()[1]) == "3√3/2 + 3/2 i ≈ 2.598076211 + 1.5i {= 3e^(πi/6)}");
    CHECK(said(degrees.lines()[2]) == "1 + i {= √2 e^(πi/4)}");
}

TEST_CASE("Complex: how much belongs to the i") {
    // Lines that say the same
    const std::pair<std::string_view, std::string_view> pairs[] = {
        {"1/2i", "(1/2) i"},
        {"(1+2i)/3i", "(1 + 2i)/(3i)"},
        {"2/3i^2", "2/(-3)"},
        {"e^2i", "e^(2i)"},
        {"e^ipi", "-1"},
        {"e^(ipi)", "-1"},
        {"2^3i", "2^(3i)"},
        {"-i^2", "1"},
        {"3i^2", "-3"},
        {"ii", "-1"},
        {"2i(3)", "6i"},
        {"i(3 + 4)", "7i"},
        {"5!i", "120i"},
        {"pii", "pi*i"},
        {"2pii", "2*pi*i"},
        {"iπ/2", "i*(π/2)"},
        {"√2i", "√(2i)"},
        {"√2 i", "√(2)*i"},
        {"sin 2i", "sin(2i)"},
        {"isin(1)", "i*sin(1)"},
        {"isqrt(2)", "i*sqrt(2)"},
        {"3ie^2", "3*i*e^2"},
        {"i|−3|", "3i"},
    };
    for (const auto& [text, meant] : pairs) {
        CAPTURE(text, meant);
        const Number value = value_of(last_line({std::string(text)}));
        CHECK(is_near(value, value_of(last_line({std::string(meant)}))));
    }
    // x^2i is x²·i, and e^ix is e^(ix).
    const Sheet sheet = sheet_of({"f(x) = x^2i", "f(3)", "g(x) = e^ix", "g(pi/2)"});
    CHECK(said(sheet.lines()[1]) == "9i {= 9e^(πi/2)}");
    CHECK(said(sheet.lines()[3]) == "i {= e^(πi/2)}");
}

TEST_CASE("Complex: i is only the imaginary unit where it is no other name") {
    // In a word, it is a letter of the name.
    check({
        {"vi", "unfinished: vi is not defined"},
        {"ai + 1", "unfinished: ai is not defined"},
        {"i1", "unfinished: i1 is not defined"},
        {"area", "unfinished: area is not defined"},
        {"speed time", "unfinished: speed and time are not defined"},
        {"a + bi", "unfinished: a and b are not defined"},
        {"e^(it)", "unfinished: t is not defined"},
        {"re", "unfinished: re is not defined"},
        {"arg + 1", "unfinished: arg is not defined"},
    });
    // But vi is v times i if there is a v.
    check({"v = 5"},
          {{"vi", "5i {= 5e^(πi/2)}"}, {"2vi + 1", "1 + 10i {≈ √101 e^(1.471127674i)}"}});
    // A line or a column of the user's own
    check({"i = 3"}, {{"2i", "6"},
                      {"i^2", "9"},
                      {"3 + 4i", "15"},
                      {"sqrt(-4)", "2i (Not a real number, because −4 is negative)"}});
    check({"i(t) = 5t"}, {{"i(2)", "10"}, {"2i(3)", "30"}});
    check({"f(i) = i^2"}, {{"f(3)", "9"}, {"f(2i)", "-4"}, {"2i", "2i {= 2e^(πi/2)}"}});
    check({"re = 6.37e6"}, {{"2re", "12740000"}, {"re(2 + 3)", "31850000"}, {"Re(1 + 2i)", "1"}});
    check({"re(t) = 5t"}, {{"re(2)", "10"}, {"Re(1 + 2i)", "1"}});
    check({"R = 2", "I = 3", "m = 4"}, {{"Re(1 + 2i)", "1"}, {"Im(1 + 2i)", "2"}, {"RI", "6"}});
    const TypedTable currents({{"i", {"1", "2"}}, {"u", {"5", "9"}}});
    const Sheet table({"", "sum(i u)", "[1, i]"}, AngleMode::Radians,
                      {{.line = 0, .typed = std::make_shared<const TypedTable>(currents)}});
    CHECK(table.lines()[1].value == 23);
}

TEST_CASE("Complex: a name can stand for such a number") {
    const Texts above{"w = 3 + 4i", "f(z) = z^2 + 1", "g(x) = |x - w|"};
    check(above, {
                     {"w", "3 + 4i {≈ 5e^(0.927295218i)}"},
                     {"w^2", "-7 + 24i {≈ 25e^(1.854590436i)}"},
                     {"2w", "6 + 8i {≈ 10e^(0.927295218i)}"},
                     {"|w|", "5"},
                     {"conj(w) w", "25"},
                     {"wi", "-4 + 3i {≈ 5e^(2.498091545i)}"},
                     {"z = w + sqrt(2)",
                      "3 + √2 + 4i ≈ 4.414213562 + 4i {≈ 5.956952356e^(0.7362100312i)}"},
                     {"f(2i)", "-3"},
                     {"f(w)", "-6 + 24i {≈ 6√17 e^(1.81577499i)}"},
                     {"f(f(1 + i))", "-2 + 4i {≈ 2√5 e^(2.034443936i)}"},
                     {"g(1)", "2√5 ≈ 4.472135955"},
                     {"g(w)", "0"},
                     {"f(1/0)", "wrong: Division by zero [0]"},
                     {"1/(w - 3 - 4i)", "wrong: Division by zero [w - 3 - 4i]"},
                 });
    // It is a point on the graph.
    CHECK(points(last_line({"w = 3 + 4i"})) == "(3, 4)");
    CHECK(points(last_line({"w = 2 - i", "u = w^2"})) == "(3, -4)");
    CHECK(points(last_line({"w = |3 + 4i|"})).empty());
    CHECK(points(last_line({"3 + 4i"})).empty());
    // Ans is the last result, real or not.
    check({"5", "2i"}, {{"Ans^2", "-4"}, {"+ 1", "1 + 2i {≈ √5 e^(1.107148718i)}"}});
    check({"2i", "5"}, {{"Ans^2", "25"}});
    // A name that another line needs before it has a value
    check({"z = r e^(i t)", "r = 2", "t = pi/2"}, {{"z", "2i {= 2e^(πi/2)}"}});
}

TEST_CASE("Complex: roots of negative numbers, and what stays an error") {
    check({
        {"sqrt(-4)", "2i (Not a real number, because −4 is negative)"},
        {"√(2 - 6)", "2i (Not a real number, because 2 − 6 is −4)"},
        {"sqrt(sin(4))", "0.869943961i (Not a real number, because sin(4) is −0.7568024953)"},
        {"(-4)^(3/2)", "-8i (Not a real number, because −4 is negative)"},
        {"(-1)^0.5", "i (Not a real number, because −1 is negative)"},
        {"(-16)^(1/4)",
         "√2 + √2 i ≈ 1.414213562 + 1.414213562i (Not a real number, because −16 is negative)"},
        {"root(-8, 4)", "1.189207115 + 1.189207115i (Not a real number, because −8 is negative)"},
        {"P(Z < 0) + sqrt(-1)", "0.5 + i (Not a real number, because −1 is negative)"},
        // Real numbers that need complex ones on the way
        {"sqrt(-4)^2", "-4 (Calculated with complex numbers, because −4 is negative)"},
        {"sqrt(-2) sqrt(-8)", "-4 (Calculated with complex numbers, because −2 is negative)"},
        // Who writes an i knows that already.
        {"sqrt(-1) + 2i", "3i {= 3e^(πi/2)}"},
        {"i sqrt(-1)", "-1"},
        // As before
        {"(-8)^(1/3)", "-2"},
        {"(-8)^(2/3)", "4"},
        {"root(-8, 3)", "-2"},
        {"(-1)^0.25", "wrong: A negative number to this power is not a real number [(-1)^0.25]"},
        {"ln(-1)", "wrong: ln needs a number greater than 0 [-1]"},
        {"asin(2)", "wrong: asin needs a number from −1 to 1 [2]"},
        // These need real numbers.
        {"i!", "wrong: This has to be a real number, but it is i [i]"},
        {"nCr(5, 2i)", "wrong: This has to be a real number, but it is 2i [2i]"},
        {"[1, 2i]", "wrong: This has to be a real number, but it is 2i [2i]"},
        {"(1, 2i)", "wrong: This has to be a real number, but it is 2i [2i]"},
        {"max(3, i)", "wrong: This has to be a real number, but it is i [i]"},
        {"P(Z < i)", "wrong: This has to be a real number, but it is i [i]"},
        {"atan(i)", "wrong: atan has no value at i and −i [i]"},
    });
    check({"w = 3 + 4i", "f(x) = sqrt(x)"},
          {{"w!", "wrong: This has to be a real number, but w is 3 + 4i [w]"},
           {"f(-4)", "2i (Not a real number, because in f(−4) x is −4)"},
           {"(f(-4), 2)",
            "wrong: f(−4): A negative number has no real square root, and x is −4 [f(-4)]"}});
    check({"w = 3 + i + sqrt(2) i"},
          {{"w!", "wrong: This has to be a real number, but w is 3 + (1 + √2) i [w]"}});
}

TEST_CASE("Complex: curves only have real values") {
    const std::string_view none = "(Its values are not real numbers, so there is no curve)";
    for (const std::string_view text :
         {"y = x^i", "h(x) = x + i", "y = e^(i x)", "y = sqrt(-4) i^x"}) {
        CAPTURE(text);
        const Sheet sheet = sheet_of({std::string(text)});
        CHECK(sheet.lines()[0].has_curve());
        CHECK(said(sheet.lines()[0]) == none);
        CHECK(std::isnan(sheet.value_at(0, 1.5)));
    }
    // Their sizes and parts are real.
    const Sheet sheet =
        sheet_of({"w = 3 + 4i", "y = |x - w|", "y = re(e^(i x))", "y = im((x + i)^3)",
                  "y = |w| x^2", "y = arg(x + i)", "y = conj(w) w x"});
    const auto value = [&sheet](std::size_t line, double x) {
        return Number(sheet.value_at(line, x));
    };
    CHECK(is_near(value(1, 1), std::sqrt(20.0)));
    CHECK(is_near(value(2, 2), std::cos(2.0)));
    CHECK(is_near(value(3, 2), 11));  // 3x² − 1
    CHECK(is_near(value(4, 2), 20));
    CHECK(is_near(value(5, 2), std::atan(0.5)));
    CHECK(is_near(value(6, 2), 50));
    for (std::size_t i = 1; i < sheet.lines().size(); ++i) CHECK(said(sheet.lines()[i]).empty());
}

TEST_CASE("Complex: derivatives and integrals of real curves with complex numbers in them") {
    const Sheet sheet =
        sheet_of({"w = 3 + 4i", "g(x) = |x - w|", "h(x) = re(e^(i x))", "k(x) = |x^2 + i x|",
                  "p(x) = im((x + i)^3)", "q(x) = arg(x + 2i)"});
    // Compared with the slope between two points beside x
    for (std::size_t i = 1; i < sheet.lines().size(); ++i) {
        for (const double x : {-2.5, 0.75, 4.0}) {
            CAPTURE(sheet.lines()[i].text, x);
            const double step = 1e-5;
            const double slope =
                (sheet.value_at(i, x + step) - sheet.value_at(i, x - step)) / (2 * step);
            CHECK(is_near(sheet.slope_at(i, x), slope, 1e-7));
        }
    }
    check({"w = 3 + 4i", "g(x) = |x - w|"}, {{"g'(5)", "√5/5 ≈ 0.4472135955"}, {"g'(3)", "0"}});
    check({
        {"∫(|x + i|, 0, 1)", "1.147793575"},
        {"∫(|x - 2i|^2, 0, 3)", "21"},
        {"∫(|1/(x + i)|, 0, 1)", "0.881373587"},
        {"∫(arg(x + i), 0, 1)", "1.131971754"},
        {"∫(|e^(i x) + 1|, 0, 3)", "3.989979946"},
        {"∫(x^2, 0, 1) i", "1/3 i ≈ 0.3333333333i {= 1/3 e^(πi/2)}"},
        {"∫(x + i, 0, 1)",
         "wrong: The values are not real numbers, so this integral cannot be calculated yet"},
        {"∫(x, 0, i)", "wrong: This has to be a real number, but it is i [i]"},
    });
    check({"w = 3 + 4i"}, {{"∫(|w| x, 0, 1)", "5/2 = 2.5"}});
}

TEST_CASE("Complex: a polynomial equation without real solutions") {
    check({
        {"x^2 + 2x + 5 = 0", "No real solution; x = -1 ± 2i"},
        {"x^2 = -1", "No real solution; x = ±i"},
        {"x^2 = -5", "No real solution; x = ±√5 i ≈ ±2.236067977i"},
        {"x^2 + x + 1 = 0", "No real solution; x = -1/2 ± √3/2 i ≈ -0.5 ± 0.8660254038i"},
        {"2x^2 + 3x + 4 = 0", "No real solution; x = -3/4 ± √23/4 i ≈ -0.75 ± 1.198957881i"},
        {"x^2 - 0.4x + 1 = 0", "No real solution; x = 0.2 ± 0.9797958971i"},
        {"x^2 - 2 sqrt(2) x + 5 = 0",
         "No real solution; x = √2 ± √3 i ≈ 1.414213562 ± 1.732050808i"},
        {"x^4 + 5x^2 + 4 = 0", "No real solution; x = ±i; x = ±2i"},
        {"t^2 + 4 = 0", "No real solution; t = ±2i"},
        {"(x^2 + 1)^2 = 0", "No real solution; x = ±i"},
        // Only the numbers of the range, which are real, are asked for.
        {"x^2 = -1, -5 < x < 5", "No real solution"},
        // Nothing is left out: these have none at all.
        {"x = x + 1", "No solution"},
        {"sin(x) = 2", "No solution"},
        {"e^x = -1", "No solution"},
    });
    // Each row can be copied, and one with ± is two numbers.
    const Line line = last_line({"x^2 + 2x + 5 = 0"});
    REQUIRE(line.rows.size() == 2);
    CHECK(line.rows[0].copies.empty());
    CHECK(line.rows[1].copies == Texts{"-1 + 2i", "-1 - 2i"});
    CHECK(line.complex_button.empty());
    CHECK(line.points.empty());  // only those of z are drawn
}

TEST_CASE("Complex: a button shows the solutions of an equation that are not real") {
    check({
        {"x^3 = 8", "x = 2 <Show 2 Complex Solutions>"},
        {"x^3 + x = 0", "x = 0 <Show 2 Complex Solutions>"},
        {"x^4 = 16", "x = -2; x = 2 <Show 2 Complex Solutions>"},
        {"x^30 = 1", "x = -1; x = 1 <Show 28 Complex Solutions>"},
        {"x^2 = 4", "x = -2; x = 2"},
        {"x^3 = 8, 0 < x < 5", "x = 2"},
        {"sin(x) = 0, 0 < x < 5", "x = π ≈ 3.141592654"},
    });
    const auto all = [](const std::string& text) {
        const Sheet sheet({"5", text}, AngleMode::Radians, {}, {}, {1});
        return said(sheet.lines().back());
    };
    CHECK(all("x^3 = 8") == "x = 2; x = -1 ± √3 i ≈ -1 ± 1.732050808i <Show Only Real Solutions>");
    CHECK(all("x^4 = 16") == "x = -2; x = 2; x = ±2i <Show Only Real Solutions>");
    CHECK(all("x^2 = 4") == "x = -2; x = 2");
    CHECK(all("3 + 4") == "7");
    const std::string many = all("x^30 = 1");
    CHECK(many.contains("x = 1/2 ± √3/2 i ≈ 0.5 ± 0.8660254038i; "));
    CHECK(many.ends_with("; and 12 more <Show Only Real Solutions>"));
    const Sheet sheet({"x^5 = 1"}, AngleMode::Radians, {}, {}, {0});
    REQUIRE(sheet.lines()[0].rows.size() == 3);
    CHECK(sheet.lines()[0].rows[2].copies ==
          Texts{"-0.8090169944 + 0.5877852523i", "-0.8090169944 - 0.5877852523i"});
}

TEST_CASE("Complex: an equation about z has all its solutions, which are points") {
    check({
        {"z^2 = 3 + 4i", "z = 2 + i; z = -2 - i"},
        {"z^3 = 8", "z = 2; z = -1 ± √3 i ≈ -1 ± 1.732050808i"},
        {"z^3 = 8i", "z = √3 + i ≈ 1.732050808 + i; z = -√3 + i ≈ -1.732050808 + i; z = -2i"},
        {"z^4 = 1", "z = -1; z = 1; z = ±i"},
        {"z^4 = -4", "z = 1 ± i; z = -1 ± i"},
        {"z^2 + 4 = 0", "z = ±2i"},
        {"z^2 = sqrt(-4)", "z = 1 + i; z = -1 - i"},
        {"(z^2 + 1)^2 = 0", "z = ±i"},
        {"(z - 2i)^3 = 0", "z = 2i"},
        {"(z - sqrt(2) i)^2 = 0", "z = √2 i ≈ 1.414213562i"},
        {"z^2 + (1 + i) z + i = 0", "z = -1; z = -i"},
        {"(3 + 4i) z = 5", "z = 3/5 - 4/5 i = 0.6 - 0.8i"},
        {"2z + i = 3z - 1", "z = 1 + i"},
        {"z^2 = 1e300 i",
         "z = 7.071067812e149 + 7.071067812e149 i; "
         "z = -7.071067812e149 - 7.071067812e149 i"},
        // The squares of these numbers are too small or too large for a double.
        {"1e-200 i z = 1e-200", "z = -i"},
        {"z/1e300*(3 + 4i)^2 = 0", "z = 0"},
        {"z/(1e200 i) = 5e-200", "z = 5i"},
        {"z^2/(1e200 i) + z = 1", "z = 1; z = -1e200 i"},
        {"z + 2i = z", "No solution"},
        {"(1 + i) z = z + i z", "Every z is a solution"},
        {"z^4 + 4 = 0, z > 0", "No real solution"},
        // Only real solutions are found where an equation is no polynomial.
        {"|z| = 3",
         "z = -3; z = 3 (Only real solutions are looked for here, because this is not a "
         "polynomial)"},
        {"e^z = -1",
         "No real solution (Only real solutions are looked for here, because this is not a "
         "polynomial)"},
        {"normalpdf(z) = 0.1", "z = -1.663518296; z = 1.663518296"},  // z is real there
        {"z! = 120", "z = 5"},
        {"(z - sqrt(2) i)^3 = 0",
         "wrong: The solutions of this equation cannot be calculated accurately"},
        {"sqrt(z) = 2i",
         "wrong: An equation with complex numbers can only be solved if it is a polynomial"},
    });
    CHECK(points(last_line({"z^3 = 8i"})) == "(1.732050808, 1) (-1.732050808, 1) (0, -2)");
    CHECK(points(last_line({"z^4 = 1"})) == "(-1, 0) (1, 0) (0, 1) (0, -1)");
    CHECK(points(last_line({"z^2 = 4"})) == "(-2, 0) (2, 0)");
    CHECK(points(last_line({"sin(z) = 0"})).empty());  // too many
    CHECK(points(last_line({"x^2 = 3 + 4i"})).empty());
}

TEST_CASE("Complex: which points no other line can move") {
    // The graph goes to these when it is first shown, but does not run after a slider.
    for (const std::string_view text : {"w = 3 + 4i", "w = 30 i", "z^2 = -4", "z^3 = 8i"}) {
        CAPTURE(text);
        CHECK(last_line({"a = 2", std::string(text)}).constant);
    }
    for (const std::string_view text : {"w = a + 2i", "w = f(i)", "z^2 = -a", "z^3 = f(2) i"}) {
        CAPTURE(text);
        CHECK_FALSE(last_line({"a = 2", "f(x) = x + 1", std::string(text)}).constant);
    }
}

TEST_CASE("Complex: equations with complex numbers in them") {
    check({
        // Whoever writes an i gets all solutions, whatever the unknown is called.
        {"x^2 = 2i", "x = 1 + i; x = -1 - i"},
        {"i x^3 = 8i", "x = 2; x = -1 ± √3 i ≈ -1 ± 1.732050808i"},
        {"(1 + i) x = 2", "x = 1 - i"},
        {"2i = x", "x = 2i"},
        {"x = 2i", ""},  // says so itself
        {"|x + 2i| = 3",
         "wrong: An equation with complex numbers can only be solved if it is a polynomial"},
        // Nothing to find
        {"i^2 = -1", "true"},
        {"e^(i pi) + 1 = 0", "true"},
        {"sqrt(-4) = 2i", "true"},
        {"sqrt(-4) = 2", "false: 2i ≠ 2"},
        {"2i = 4", "false: 2i ≠ 4"},
        // These are no functions called re and conj.
        {"re(z) = 3",
         "z = 3 (Only real solutions are looked for here, because this is not a polynomial)"},
    });
    check({"w = 3 + 4i"}, {
                              {"x^2 + w = 0", "x = -1 + 2i; x = 1 - 2i"},
                              {"|w| x^2 = 20", "x = -2; x = 2"},
                              {"2^x = |w|", "x = 2.321928095"},
                              {"conj(w) w x = 50", "x = 2"},
                              {"z = w + 1", "4 + 4i {= 4√2 e^(πi/4)}"},
                              {"w = 5", "wrong: w is already defined in another line [w]"},
                          });
}

TEST_CASE("Complex: a fit needs real numbers") {
    const auto fit = [](const std::string& text, const Texts& above = {}) {
        const TypedTable table({{"t", {"0", "1", "2", "3"}}, {"v", {"1", "3.1", "4.9", "7.2"}}});
        Texts texts{""};
        texts.insert(texts.end(), above.begin(), above.end());
        texts.push_back(text);
        const Sheet sheet(texts, AngleMode::Radians,
                          {{.line = 0, .typed = std::make_shared<const TypedTable>(table)}});
        return said(sheet.lines().back());
    };
    CHECK(fit("v = i t + b") ==
          "wrong: i is the imaginary unit, so it cannot be a number to look for. Use another "
          "letter [i]");
    CHECK(fit("v = u + w t", {"w = 3 + 4i"}) ==
          "wrong: A fit needs real numbers, but w is not one [w]");
    CHECK(fit("v = u + |w| t", {"w = 3 + 4i"}) == "u = -3.45");
    CHECK(fit("v = i t + b", {"i = 2"}) == "b = 1.05");
}

TEST_CASE("Complex: names are offered while one types") {
    const auto offered = [](std::string_view keys, Texts lines = {}) {
        lines.emplace_back();
        calc::sheet::Editor editor;
        for (const char key : keys) {
            const Sheet sheet = sheet_of(lines);
            editor.set_names(sheet.names(), sheet.lines().back().parameter);
            editor.type(std::string(1, key));
            lines.back() = editor.text();
        }
        std::string all;
        for (const auto& name : completions(sheet_of(lines), lines.size() - 1, editor).names) {
            all += (all.empty() ? "" : ", ") + name.name + ": " + name.detail;
        }
        return all;
    };
    CHECK(offered("con") == "conj: Conjugate, as in conj(3 + 4i)");
    CHECK(offered("ima") == "imag: Imaginary part, also im(3 + 4i)");
    CHECK(offered("rea") == "real: Real part, also re(3 + 4i)");
    CHECK(offered("2icon") == "conj: Conjugate, as in conj(3 + 4i)");  // as behind pi
    CHECK(offered("wa", {"wave = 3 + 4i"}) == "wave: 3 + 4i");
    CHECK(offered("wa", {"w = 3 + 4i", "wave = w^2"}) == "wave: -7 + 24i");
}

TEST_CASE("Complex: in the C interface") {
    const char* const texts[] = {"w = 3 + 4i", "|w|", "x^3 = 8", "z^2 = -4", "e^(2i)", "x^2 = 4"};
    CalcLineChoice choices[std::size(texts)] = {};
    CalcSheet* const sheet = calc_sheet_create(texts, std::size(texts), false, nullptr, 0, choices);
    const CalcLine number = calc_sheet_line(sheet, 0);
    CHECK((number.kind == CalcLineVariable && std::isnan(number.value)));
    CHECK(number.result == nullptr);  // the line says it itself
    REQUIRE(number.polar != nullptr);
    CHECK(number.polar->text == std::string("≈ 5e^(0.927295218i)"));
    CHECK(number.polar->formula != nullptr);
    REQUIRE(number.polar->copy_count == 1);
    CHECK(number.polar->copies[0] == std::string("5e^(0.927295218i)"));
    REQUIRE(number.point_count == 1);
    CHECK((number.points[0].x == 3 && number.points[0].y == 4));
    CHECK((calc_sheet_line(sheet, 1).value == 5 && calc_sheet_line(sheet, 1).polar == nullptr));
    CHECK(calc_sheet_line(sheet, 2).complex_button == std::string("Show 2 Complex Solutions"));
    CHECK(calc_sheet_line(sheet, 2).row_count == 1);
    const CalcLine about_z = calc_sheet_line(sheet, 3);
    CHECK((about_z.point_count == 2 && about_z.points[1].y == -2));
    CHECK((about_z.row_count == 1 && about_z.rows[0].copy_count == 2));
    CHECK(about_z.complex_button == std::string());
    CHECK(calc_sheet_line(sheet, 4).polar == nullptr);
    CHECK(calc_sheet_line(sheet, 5).complex_button == std::string());
    calc_sheet_destroy(sheet);

    choices[2].all_solutions = true;
    CalcSheet* const all = calc_sheet_create(texts, std::size(texts), false, nullptr, 0, choices);
    CHECK(calc_sheet_line(all, 2).complex_button == std::string("Show Only Real Solutions"));
    CHECK(calc_sheet_line(all, 2).row_count == 2);
    calc_sheet_destroy(all);
}

namespace {

// A random calculation with whole complex numbers, as a line and as its value. The largest number
// on the way tells how much rounding there can be.
struct Random {
    std::mt19937 engine;
    double largest = 0;

    int below(int count) { return std::uniform_int_distribution<int>(0, count - 1)(engine); }

    std::pair<std::string, Number> make(int depth) {
        std::pair<std::string, Number> made = depth == 0 ? number() : combined(depth);
        largest = std::max(largest, std::abs(made.second));
        return made;
    }
    std::pair<std::string, Number> number() {
        const int re = below(10);
        const int im = below(10);
        switch (below(4)) {
            case 0:
                return {std::to_string(re), re};
            case 1:
                return {std::format("{}i", im), Number(0, im)};
            case 2:
                return {std::format("({} + {}i)", re, im), Number(re, im)};
            default:
                return {std::format("({} - {}i)", re, im), Number(re, -im)};
        }
    }
    std::pair<std::string, Number> combined(int depth) {
        const auto [a, x] = make(depth - 1);
        switch (below(9)) {
            case 0:
                return {"(" + a + " + " + make_right(depth, x, 0), right_};
            case 1:
                return {"(" + a + " - " + make_right(depth, x, 1), right_};
            case 2:
            case 3:
                return {"(" + a + " * " + make_right(depth, x, 2), right_};
            case 4:
                return {"(" + a + ")^2", x * x};
            case 5:
                return {"conj(" + a + ")", std::conj(x)};
            case 6:
                return {"abs(" + a + ")", std::abs(x)};
            case 7:
                return {"(re(" + a + ") - i im(" + a + "))", std::conj(x)};
            default: {
                const int re = 1 + below(5);
                const int im = below(5);
                return {std::format("(({})/({} + {}i))", a, re, im), x / Number(re, im)};
            }
        }
    }
    std::string make_right(int depth, const Number& x, int operation) {
        const auto [b, y] = make(depth - 1);
        right_ = operation == 0 ? x + y : operation == 1 ? x - y : x * y;
        return b + ")";
    }
    Number right_{};
};

}  // namespace

TEST_CASE("Complex: random calculations have the value that the C++ library finds") {
    Random random{.engine = std::mt19937(test_seed(230))};
    int complex = 0;
    for (int i = 0; i < 1500; ++i) {
        random.largest = 0;
        const auto [text, value] = random.make(1 + random.below(4));
        CAPTURE(text, value);
        const Line line = last_line({text});
        REQUIRE((line.value || line.complex));
        const double rounding = 1e-13 * std::max(random.largest, 1.0);
        CHECK(std::abs(value_of(line) - value) <= rounding);
        complex += line.complex ? 1 : 0;
        // What a click on the result or on its polar form copies is the same number again.
        std::vector<std::string> copies = line.copies;
        if (line.polar)
            copies.insert(copies.end(), line.polar->copies.begin(), line.polar->copies.end());
        for (const std::string& copy : copies) {
            CAPTURE(copy);
            CHECK(is_near(value_of(last_line({copy})), value_of(line), 1e-8));
            const Sheet degrees = sheet_of({copy}, AngleMode::Degrees);
            CHECK(is_near(value_of(degrees.lines()[0]), value_of(line), 1e-8));
        }
    }
    CHECK(complex > 700);
}

TEST_CASE("Complex: random equations have the solutions that they are made of") {
    std::mt19937 engine(test_seed(231));
    const auto below = [&engine](int count) {
        return std::uniform_int_distribution<int>(0, count - 1)(engine);
    };
    for (int i = 0; i < 150; ++i) {
        std::vector<Number> right;
        std::string text;
        const int degree = 1 + below(4);
        for (int k = 0; k < degree; ++k) {
            const int re = below(9) - 4;
            const int im = below(9) - 4;
            right.emplace_back(re, im);
            text += std::format("(z - ({} + {}i))", re, im);
        }
        // The same solutions, also if the numbers become very small or very large. They are no
        // exact fractions then, so a root that is there twice could not be found accurately.
        constexpr std::array<std::string_view, 5> kFactors{"", " (1 + 2i)", "/1e250 (1 + 2i)",
                                                           "*1e250 (1 + 2i)", "*1e-170 (3 - i)"};
        const bool twice = std::ranges::any_of(
            right, [&right](const Number& root) { return std::ranges::count(right, root) > 1; });
        text += std::format("{} = 0", kFactors[static_cast<std::size_t>(below(twice ? 2 : 5))]);
        CAPTURE(text);
        const Line line = last_line({text});
        std::vector<Number> found;
        for (const auto& [x, y] : line.points) found.emplace_back(x, y);
        for (const Number& root : right) {
            CHECK(std::ranges::any_of(found,
                                      [&](const Number& z) { return std::abs(z - root) < 1e-9; }));
        }
        for (const Number& z : found) {
            CHECK(std::ranges::any_of(
                right, [&](const Number& root) { return std::abs(z - root) < 1e-9; }));
        }
    }
}
