// Lines that fit a formula to the columns of a table (docs/07-mac-app.md, section 3, step 22). How
// the numbers are found is in fit_tests.cpp. Expected numbers without a source were calculated
// another way: with 60 digits, by Gauss and Newton.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <cmath>
#include <cstddef>
#include <iterator>
#include <memory>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "calc/sheet/completion.hpp"
#include "calc/sheet/copied.hpp"
#include "calc/sheet/editor.hpp"
#include "calc/sheet/formula.hpp"
#include "calc/sheet/sheet.hpp"
#include "calc/sheet/table.hpp"
#include "calc/sheet/typed.hpp"
#include "calc_sheet.h"

namespace {

using calc::expr::AngleMode;
using calc::sheet::Line;
using calc::sheet::LineKind;
using calc::sheet::PlacedTable;
using calc::sheet::Sheet;
using calc::sheet::TypedColumn;
using calc::sheet::TypedTable;
using Catch::Matchers::WithinRel;
using Texts = std::vector<std::string>;
// A heading, and the cells with spaces between them; _ is an empty one
using Columns = std::vector<std::pair<std::string, std::string>>;

std::shared_ptr<const TypedTable> table(const Columns& columns) {
    std::vector<TypedColumn> typed;
    for (const auto& [heading, cells] : columns) {
        TypedColumn& column = typed.emplace_back(TypedColumn{.heading = heading});
        std::istringstream all(cells);
        for (std::string cell; all >> cell;) column.cells.push_back(cell == "_" ? "" : cell);
    }
    return std::make_shared<const TypedTable>(std::move(typed));
}

// A sheet with the table in line 0, and the lines below it.
Sheet below(const Columns& columns, Texts lines, AngleMode angle_mode = AngleMode::Radians) {
    lines.insert(lines.begin(), "");
    return Sheet(lines, angle_mode, {{.line = 0, .typed = table(columns)}});
}

// A message with ordinary spaces in it.
std::string plain(std::string text) {
    for (std::size_t at = 0; (at = text.find("\u00A0", at)) != std::string::npos;) {
        text.replace(at, 2, " ");
    }
    return text;
}

// "u = 0.3070909091; a = 1.936848485; R² 0.9995; r 0.9997", or what is wrong.
std::string found(const Line& line) {
    if (!line.problem.message.empty()) return plain(line.problem.message);
    std::string text = line.result_text;
    if (!line.fit) return text;
    if (!line.fit->r_squared_text.empty()) text += "; R² " + line.fit->r_squared_text;
    if (!line.fit->r_text.empty()) text += "; r " + line.fit->r_text;
    return text;
}
std::string found(const Columns& columns, const std::string& line,
                  AngleMode angle_mode = AngleMode::Radians) {
    return found(below(columns, {line}, angle_mode).lines()[1]);
}

Texts notes(const Columns& columns, const std::string& line) {
    const Sheet sheet = below(columns, {line});
    REQUIRE(sheet.lines()[1].fit);
    Texts all;
    for (const std::string& note : sheet.lines()[1].fit->notes) all.push_back(plain(note));
    return all;
}

std::string copied(const Columns& columns, const std::string& line) {
    const Sheet sheet = below(columns, {line});
    REQUIRE(sheet.lines()[1].fit);
    return sheet.lines()[1].fit->copied;
}

// A trolley that speeds up, a cup of tea that cools down, pendulums, a lens
const Columns kTrolley = {{"t (s)", "0 0.5 1 1.5 2 2.5 3 3.5 4 4.5"},
                          {"v (m/s)", "0.31 1.22 2.28 3.16 4.27 5.09 6.21 7.05 8.12 8.94"}};
const Columns kTea = {{"t", "0 2 4 6 8 10 12 15 20 25 30"},
                      {"T", "86.0 77.4 69.9 63.6 58.0 53.3 49.2 44.1 37.7 33.4 30.3"}};
const Columns kPendulum = {{"L", "0.2 0.4 0.6 0.8 1.0"}, {"T", "0.90 1.27 1.55 1.79 2.01"}};
const Columns kLens = {{"u", "20 25 30 40 50 60"}, {"v", "60 37.5 30 24 21.43 20"}};
const Columns kGrowth = {{"x", "1 2 3 4 5 6"}, {"y", "5.1 7.4 9.2 14.8 18.1 29.6"}};
const Columns kShort = {{"t", "0 1 2 3"}, {"v", "1 3.1 4.9 7.2"}};

}  // namespace

TEST_CASE("Fit line: which lines look for letters") {
    const auto letters = [](const std::string& line, const Texts& above = {}) {
        Texts lines = above;
        lines.push_back(line);
        return below(kTrolley, lines).lines().back().letters;
    };
    CHECK(letters("v = u + a t") == Texts{"u", "a"});
    CHECK(letters("v(t) = u + a t") == Texts{"u", "a"});
    CHECK(letters("v ~ u + a t") == Texts{"u", "a"});
    CHECK(letters("v ∼ u + a t") == Texts{"u", "a"});
    CHECK(letters("v = m t + b") == Texts{"m", "b"});
    CHECK(letters("v = mt + b") == Texts{"m", "b"});
    CHECK(letters("v = ab^t") == Texts{"a", "b"});
    CHECK(letters("v = ae^(kt)") == Texts{"a", "k"});
    CHECK(letters("v = A(t - h)^2 + k") == Texts{"A", "h", "k"});
    CHECK(letters("v = v0 + g t") == Texts{"v0", "g"});
    CHECK(letters("v = speed time") == Texts{"speed", "time"});
    CHECK(letters("1/v = p/t + q") == Texts{"p", "q"});
    CHECK(letters("v^2 = k t") == Texts{"k"});
    CHECK(letters("v - 3 = k t") == Texts{"k"});
    CHECK(letters("v = c") == Texts{"c"});
    CHECK(letters("t = k v") == Texts{"k"});
    // With letters that have values, there are fewer to look for, or none.
    CHECK(letters("v = u + a t", {"u = 0.3"}) == Texts{"a"});
    CHECK(letters("v = u + a t", {"u = 0.3", "a = 2"}).empty());
    CHECK(letters("v = 2t + 0.3").empty());
    CHECK(letters("v = c t^2 + f(t)", {"f(x) = x + 1"}) == Texts{"c"});

    // These say something else.
    const auto kind = [](const Columns& columns, const std::string& line) {
        const Line only = below(columns, {line}).lines()[1];
        CHECK_FALSE(only.fit);
        CHECK(only.letters.empty());
        return only.kind;
    };
    CHECK(kind(kGrowth, "y = 2x + 1") == LineKind::Curve);
    CHECK(kind(kGrowth, "x + 1") == LineKind::Curve);
    CHECK(kind(kGrowth, "f(x) = x^2") == LineKind::Function);
    CHECK(kind(kTrolley, "f(v) = v^2") == LineKind::Function);
    CHECK(kind(kTrolley, "v = 3") == LineKind::Variable);
    CHECK(kind(kTrolley, "2 + 3") == LineKind::Number);
    CHECK(kind(kTrolley, "x^2 = 4") == LineKind::Equation);
    CHECK(found(kGrowth, "x^2 = a") == "a is not defined");

    // Beside a table without x, an equation with x is a curve as in any sheet, and v(x) = … says
    // what the function v is, unless somebody has to look for its letters.
    const Columns other = {{"r", "1 2 3"}, {"y", "4 5 9"}, {"v", "3 3 8"}};
    CHECK(kind(other, "2x + y = 5") == LineKind::Curve);
    CHECK(kind(other, "x y = 6") == LineKind::Curve);
    CHECK(kind(other, "3 = x + y") == LineKind::Curve);
    CHECK(kind(other, "v(x) = 3x + 1") == LineKind::Function);
    CHECK(below(other, {"v(t) = 3t + 1", "v(2)", "mean(v)"}).lines()[2].result_text == "7");
    const Line wrong = below(other, {"v(t) = m t + b"}).lines()[1];
    CHECK(wrong.problem.message == "t is not a column of this table");
    CHECK(wrong.problem.instead == "r");
    CHECK(found(other, "v(y) = m y + b") == "y is not the first column of this table");

    // The T of a column T^2 is not that of a transposed matrix A^T.
    CHECK(found({{"T^2 (s^2)", ""}, {"x", "4 5"}}, "x^2 = a") == "a = 20.5");
}

TEST_CASE("Fit line: the numbers for a trolley") {
    const Sheet sheet = below(
        kTrolley, {"v = u + a t", "v(6)", "∫(v(t), 0, 4)", "v'(6)", "u + 1", "s = u t + a t^2/2"});
    const Line& fit = sheet.lines()[1];
    CHECK(found(fit) == "u = 0.3070909091; a = 1.936848485; R² 0.9995; r 0.9997");
    CHECK(fit.kind == LineKind::Function);
    CHECK(fit.name == "v");
    CHECK(fit.parameter == "t");
    CHECK(fit.rows[1].copies == Texts{"1.936848485"});
    REQUIRE(fit.fit);
    CHECK(fit.fit->table == 0);
    CHECK(fit.fit->column == 1);
    CHECK(fit.fit->points == 10);
    CHECK_THAT(fit.fit->r_squared, WithinRel(0.999488513044, 1e-11));
    CHECK(fit.fit->copied == "v = 0.3070909091 + 1.936848485t");
    CHECK(latex(fit.fit->label) == "v = 0.3071 + 1.937t");
    CHECK(latex(fit.fit->y) == "v");
    CHECK(fit.fit->residuals == "v - v(t)");
    CHECK(fit.fit->notes.empty());
    CHECK(fit.fit->unsuitable.empty());
    // Other lines can use the numbers and the curve.
    CHECK(sheet.lines()[2].result_text == "11.92818182");
    CHECK(sheet.lines()[3].result_text == "16.72315152");
    CHECK(sheet.lines()[4].result_text == "1.936848485");
    CHECK(sheet.lines()[5].result_text == "1.307090909");
    CHECK(sheet.value_at(1, 6) == *sheet.lines()[2].value);
    CHECK(sheet.derivative_text(1) == "v'(x)");
    CHECK(sheet.integrand_text(1) == "v(x)");
}

TEST_CASE("Fit line: what a TI-84 finds") {
    // LinReg, ExpReg, PwrReg and LnReg of a TI-84 Plus CE, in an emulator, for the same points
    CHECK(found(kGrowth, "y = m x + b") ==
          "m = 4.577142857; b = -1.986666667; R² 0.9017; r 0.9496");
    CHECK(found(kGrowth, "y = a b^x") == "a = 3.583120452; b = 1.407011915; R² 0.9889");
    CHECK(found(kGrowth, "y = a x^n") == "a = 4.290851967; n = 0.9255347556; R² 0.9114");
    CHECK(found(kGrowth, "y = a + b ln(x)") == "a = 1.251431135; b = 11.65655646; R² 0.7336");
    CHECK(found(kGrowth, "y = a e^(k x)") == "a = 3.583120452; k = 0.3414682463; R² 0.9889");
    CHECK(found(kGrowth, "y = a e^(-k x)") == "a = 3.583120452; k = -0.3414682463; R² 0.9889");
    CHECK(found(kGrowth, "y = a*2^(x/T)") == "a = 3.583120452; T = 2.029902306; R² 0.9889");
    CHECK(copied(kGrowth, "y = a b^x") == "y = 3.583120452*1.407011915^x");
    CHECK(copied(kGrowth, "y = a e^(k x)") == "y = 3.583120452e^(0.3414682463x)");
    CHECK(copied(kGrowth, "y = a x^n") == "y = 4.290851967x^0.9255347556");
}

TEST_CASE("Fit line: with the functions for counting and for distributions") {
    const auto bell = [](const std::string& sign) {
        std::string cells;
        for (const char* const y :
             {"0.1", "0.9", "4.3", "12.4", "18.6", "15.2", "6.9", "1.8", "0.2"}) {
            cells += sign + y + " ";
        }
        return Columns{{"x", "1 2 3 4 5 6 7 8 9"}, {"y", cells}};
    };
    const Columns peas = bell("");
    const std::string numbers = "a = 60.38865469; m = 5.178462206; s = 1.284473059; R² 0.9999";
    CHECK(found(peas, "y ~ a normalpdf(x, m, s)") == numbers);
    CHECK(found(peas, "y ~ a e^(-((x - m)/s)^2/2)/(s sqrt(2pi))") == numbers);
    CHECK(found(bell("-"), "y ~ a normalpdf(x, m, s)") == "a = -" + numbers.substr(4));
    CHECK(found({{"height", "150 155 160 165 170 175 180 185 190"},
                 {"girls", "2 6 13 27 31 24 11 5 1"}},
                "girls ~ a normalpdf(height, m, s)") ==
          "a = 593.5616558; m = 169.4448958; s = 7.598599255; R² 0.994");
    // A function of the sheet with one of them in it
    CHECK(found(below(peas, {"y ~ a f(x - m)", "f(x) = normalpdf(x, 0, s)", "s = 2"}).lines()[1]) ==
          "a = 71.95866109; m = 5.186541573; R² 0.8191");

    // Without a letter in them, all of them are numbers for the fit: 3 n! + 1 and 5 nCr(4, n).
    CHECK(found({{"n", "1 2 3 4"}, {"w", "4 7 19 73"}}, "w ~ a n! + b") == "a = 3; b = 1; R² 1");
    CHECK(found({{"n", "0 1 2 3 4"}, {"w", "5 20 30 20 5"}}, "w ~ a nCr(4, n)") == "a = 5; R² 1");
    // And with one, the line says which of them.
    CHECK(found(peas, "y ~ a tpdf(x, n)") == "A fit cannot look for n in tpdf(x, n)");
    CHECK(found(peas, "y ~ a normalcdf(0, x, m, s)") ==
          "A fit cannot look for m and s in normalcdf(0, x, m, s)");
    CHECK(found(peas, "y ~ (a x)! + b") == "A fit cannot look for a in (ax)!");
    CHECK(found(below(peas, {"y ~ a f(b x) + c", "f(x) = x!"}).lines()[1]) ==
          "A fit cannot look for b in f(bx)");
    CHECK(found(below(peas, {"y ~ a ln(f(x)) + b", "f(x) = x - 3"}).lines()[1]) ==
          "a = -8.201953547; b = 18.1771188; R² 0.5358");
    CHECK(below(peas, {"y ~ a ln(f(x)) + b", "f(x) = x - 3"}).lines()[1].fit->notes ==
          Texts{"3 rows are left out, because ln(f(x)) has no value there"});
}

TEST_CASE("Fit line: ln y or y itself") {
    const PlacedTable placed{.line = 0, .typed = table(kGrowth)};
    const Texts lines = {"", "y = a b^x"};
    const Sheet by_ln(lines, AngleMode::Radians, {placed});
    const Sheet itself(lines, AngleMode::Radians, {placed}, {1});
    CHECK(by_ln.lines()[1].fit->of_ln);
    CHECK(by_ln.lines()[1].fit->has_choice);
    CHECK(latex(by_ln.lines()[1].fit->y) == "y");
    CHECK(latex(by_ln.lines()[1].fit->ln_y) == "\\ln(y)");
    CHECK(found(itself.lines()[1]) == "a = 3.259427916; b = 1.437506566; R² 0.9853");
    CHECK_FALSE(itself.lines()[1].fit->of_ln);
    CHECK(itself.lines()[1].fit->has_choice);
    // Where there is no choice, that does not matter.
    const Sheet line({"", "y = m x + b"}, AngleMode::Radians, {placed}, {1});
    CHECK_FALSE(line.lines()[1].fit->has_choice);
    CHECK(found(line.lines()[1]) == "m = 4.577142857; b = -1.986666667; R² 0.9017; r 0.9496");

    // No logarithm of a y that is not above 0
    const Columns below_0 = {{"x", "0 1 2 3"}, {"y", "-1 -2.1 -3.9 -8.2"}};
    CHECK(notes(below_0, "y = a b^x") == Texts{"Fitted to y itself, because ln needs y above 0"});
    CHECK(notes(kShort, "v = a t^n") == Texts{"Fitted to v itself, because ln needs t above 0"});
    // Those with something more than a product are always fitted to y itself.
    for (const char* text : {"y = a e^(k x) + c", "y = a x e^(k x)", "y = a e^(-k x^2)",
                             "y = c/(1 + a e^(-k x))", "y = m x + b", "y = a*2^x"}) {
        INFO(text);
        const Sheet sheet = below(kGrowth, {text});
        REQUIRE(sheet.lines()[1].fit);
        CHECK_FALSE(sheet.lines()[1].fit->has_choice);
    }
    // A −y that is above 0 has one.
    const Columns minus = {{"x", "0 1 2"}, {"y", "-1 -2.1 -3.9"}};
    CHECK(below(minus, {"-y = a b^x"}).lines()[1].fit->of_ln);
}

TEST_CASE("Fit line: formulas of physics") {
    CHECK(found(kTea, "T = Ta + (T0 - Ta) e^(-k t)") ==
          "Ta = 23.61716429; T0 = 85.99355962; k = 0.0743024115; R² 0.999996");
    CHECK(found(kTea, "T = a e^(-k t) + c") ==
          "a = 62.37639533; k = 0.0743024115; c = 23.61716429; R² 0.999996");
    CHECK(found(kPendulum, "T^2 = k L") == "k = 4.023654545; R² 0.9999");
    CHECK(found(kPendulum, "T = 2pi sqrt(L/g)") == "g = 9.812738321; R² 0.99992");
    CHECK(found(kLens, "1/v = 1/f - 1/u") == "f = 15.00011666; R² 0.99999999");
    const Line lens = below(kLens, {"1/f = 1/u + 1/v"}).lines()[1];
    CHECK(found(lens) == "To find f, write it after the =");
    CHECK(lens.problem.instead == "1/u + 1/v = 1/f");
    CHECK((lens.problem.from == 0 && lens.problem.to == lens.text.size()));
    CHECK(found(kLens, lens.problem.instead) == "f = 15.00011666");
    CHECK(found({{"P", "1 2 4"}, {"V", "8 4 2"}}, "P V = k") == "k = 8");
    CHECK(found({{"t", "0 1 2 3"}, {"V", "12 7.3 4.4 2.7"}}, "V = V0 e^(-t/RC)") ==
          "V0 = 11.99025808; RC = 2.007534503; R² 0.99996");
    CHECK(found({{"s", "0 1 2 3"}, {"v", "4 4.9 5.7 6.4"}}, "v^2 = u^2 + 2a s") ==
          "u = 3.982587099; a = 4.168; R² 0.9998");
    CHECK(found({{"x", "1 2 5 10 20"}, {"y", "1.9 3.2 5.1 6.6 7.9"}}, "y = V x/(K + x)") ==
          "V = 9.400161504; K = 4.05766963; R² 0.9986");
    CHECK(found({{"x", "1 2 3 4 5 6 7"}, {"y", "0.4 1.9 4.4 6.1 4.2 1.7 0.5"}},
                "y = A e^(-(x - m)^2/(2 s^2))") ==
          "A = 5.976856167; m = 3.963642597; s = 1.280273231; R² 0.9979");
    CHECK(found({{"t", "0 1 2 3 4 5 6 7 8"}, {"x", "5.0 2.3 -1.8 -3.6 -2.1 0.9 2.6 1.8 -0.4"}},
                "x = A e^(-g t) cos(w t)") ==
          "A = 4.965791175; g = 0.1023989068; w = 1.005428597; R² 0.9997");
    // Angles as they are set
    const Columns wave = {{"t", "0 30 60 90 120 150 180"}, {"y", "1 2.4 3.5 4.1 3.4 2.6 0.9"}};
    CHECK(found(wave, "y = a sin(t) + c", AngleMode::Degrees) ==
          "a = 3.001403779; c = 0.9569440862; R² 0.9917");
    CHECK(found(wave, "y = a sin(b t + c) + d", AngleMode::Degrees) ==
          "a = 2.936602414; b = 1.014293633; c = -1.402693576; d = 1.024415579; R² 0.9917");
}

TEST_CASE("Fit line: exact points give exact numbers") {
    CHECK(found({{"x", "1 2 3 4"}, {"y", "0.3 0.6 0.9 1.2"}}, "y = m x + b") ==
          "m = 0.3; b = 0; R² 1; r 1");
    CHECK(found({{"x", "0 1 2 3"}, {"y", "2 6 18 54"}}, "y = a b^x") == "a = 2; b = 3; R² 1");
    CHECK(found({{"x", "1 2 3 4"}, {"y", "7 5 3 1"}}, "y = m x + b") ==
          "m = -2; b = 9; R² 1; r −1");
    // Not exact, but close: R² shows how far from 1 it is.
    CHECK(found({{"x", "0 1 2 3"}, {"y", "0 1 2 3.0001"}}, "y = m x + b") ==
          "m = 1.00003; b = -2e-5; R² 0.9999999994; r 0.9999999997");
    CHECK(copied({{"x", "1 2 3 4"}, {"y", "0.3 0.6 0.9 1.2"}}, "y = m x + b") == "y = 0.3x");
    CHECK(copied({{"x", "1 2 3 4"}, {"y", "7 5 3 1"}}, "y = b + m x") == "y = 9 - 2x");
    CHECK(copied({{"x", "1 2 3 4"}, {"y", "2 5 10 17"}}, "y = a x^2 + b x + c") == "y = x^2 + 1");
}

TEST_CASE("Fit line: the formula and R² for a text") {
    const auto whole = [](const std::string& cells) {
        const Sheet all = below({{"x", "0 1 2 3"}, {"y", cells}}, {"y = m x + b"});
        const auto formula = calc::sheet::whole_line(
            all.lines()[1], calc::sheet::read_typed(all.lines()[1].text, all.names(1), "x"));
        return formula ? calc::sheet::latex(*formula) : "nothing";
    };
    CHECK(whole("0 1 2 4") ==
          "\\begin{aligned}& y = 1.3x - 0.2 \\\\ & R^{2} = 0.9657\\end{aligned}");
    CHECK(whole("1 3 5 7") == "\\begin{aligned}& y = 2x + 1 \\\\ & R^{2} = 1\\end{aligned}");
    CHECK(whole("1 3 5 7.000001") ==
          "\\begin{aligned}& y = 2x + 1 \\\\ & R^{2} > 0.9999999999\\end{aligned}");
}

TEST_CASE("Fit line: letters that have a value stay") {
    const auto lines = [](const Texts& above, const std::string& line) {
        Texts all = above;
        all.push_back(line);
        const Sheet sheet = below(kGrowth, all);
        const Line& fit = sheet.lines().back();
        REQUIRE(fit.fit);
        return std::pair(found(fit), fit.fit->notes);
    };
    CHECK(lines({"b = 0"}, "y = m x + b") ==
          std::pair(std::string("m = 4.118681319; R² 0.8905"), Texts{"b stays 0"}));
    CHECK(lines({"b = 0", "m = 4"}, "y = m x + b").second.empty());
    CHECK(lines({"b = 1", "c = 1/3"}, "y = a x^2 + b x + c").second ==
          Texts{"b = 1 and c = 1/3 stay as they are"});
    CHECK(lines({}, "y = a e x").second ==
          Texts{"e is 2.718… here. For a number to find, use another letter"});
    CHECK(lines({}, "y = a e^(k x)").second.empty());
    // A formula with all of its values shows how well it fits.
    CHECK(lines({"b = -2", "m = 4.5"}, "y = m x + b").first == "; R² 0.9002");
    CHECK(found(kShort, "v = 2.04t + 0.99") == "; R² 0.998");
    CHECK(found(kShort, "v = 50t") == "; R² −1516.3362");
}

TEST_CASE("Fit line: the nearest table with its columns") {
    const Columns first = {{"t", "0 1 2"}, {"v", "0 1 2"}};
    const Columns second = {{"t", "0 1 2"}, {"v", "0 2 4"}, {"w", "1 1 2"}};
    const Sheet sheet({"v = a t", "", "v = b t", "", "v = c t", "w = d t"}, AngleMode::Radians,
                      {{.line = 1, .typed = table(first)}, {.line = 3, .typed = table(second)}});
    CHECK(found(sheet.lines()[0]) == "a = 1; R² 1");
    CHECK(found(sheet.lines()[2]) == "b = 1; R² 1");
    CHECK(found(sheet.lines()[4]) == "c = 2; R² 1");
    CHECK(found(sheet.lines()[5]) == "d = 1; R² −0.5");
    CHECK(sheet.lines()[2].fit->table == 0);
    CHECK(sheet.lines()[4].fit->table == 1);
    // w is only in the table below.
    const Sheet other({"", "w = d t", ""}, AngleMode::Radians,
                      {{.line = 0, .typed = table(first)}, {.line = 2, .typed = table(second)}});
    CHECK(other.lines()[1].fit->table == 1);
}

TEST_CASE("Fit line: two fits with the same letters") {
    const Sheet sheet = below(kShort, {"v = m t + b", "v = m t", "2m", "v(3)", "b", "v = c t^2"});
    CHECK(found(sheet.lines()[1]) == "m = 2.04; b = 0.99; R² 0.998; r 0.999");
    CHECK(found(sheet.lines()[2]) == "m = 2.464285714; R² 0.9308");
    CHECK(found(sheet.lines()[3]) == "m has two values, because two lines look for it");
    CHECK(found(sheet.lines()[4]) == "v has two curves, because two lines fit v");
    CHECK(sheet.lines()[5].result_text == "0.99");
    CHECK(sheet.lines()[1].has_curve());
    CHECK(sheet.lines()[2].has_curve());
    // Then the residuals must not need the name of the curve, nor a letter with two values.
    CHECK(sheet.lines()[1].fit->residuals == "v - (2.04t + 0.99)");
    CHECK(sheet.lines()[6].fit->residuals == "v - c t^2");
    // A column that was made while there was only one of them
    Columns columns = kShort;
    columns.push_back({"v - v(t)", ""});
    CHECK(below(columns, {"v = m t + b"}).tables()[0].columns()[2].problem.message.empty());
    CHECK(below(columns, {"v = m t + b", "v = c t^2"}).tables()[0].columns()[2].problem.message ==
          "v has two curves, because two lines fit v");
}

TEST_CASE("Fit line: a letter that is a function or a column somewhere else") {
    const auto lines = [](const std::string& fit, const Texts& more) {
        Texts texts{"", fit, ""};
        texts.insert(texts.end(), more.begin(), more.end());
        const Sheet sheet(texts, AngleMode::Radians,
                          {{.line = 0, .typed = table({{"t", "1 2 3"}, {"L", "3 5 7"}})},
                           {.line = 2, .typed = table({{"r", "1 2"}, {"v", "4 6"}})}});
        return sheet.lines();
    };
    // The v of this table is a letter, whatever v is in the other one.
    CHECK(lines("L = v t + b", {})[1].result_text == "v = 2; b = 1");
    CHECK(lines("L = a t + mean(v)", {})[1].result_text == "a = 0.2857142857");
    // But a function v can have no value alone.
    CHECK(plain(lines("L = v t + b", {"v(x) = 3"})[1].problem.message) ==
          "v is a function: write v(2)");
}

TEST_CASE("Fit line: the notes say which letters have a value already") {
    const auto notes = [](const Texts& above, const std::string& fit) {
        Texts texts{""};
        texts.insert(texts.end(), above.begin(), above.end());
        texts.push_back(fit);
        const Sheet sheet(texts, AngleMode::Radians, {{.line = 0, .typed = table(kShort)}});
        return sheet.lines().back().fit->notes;
    };
    CHECK(notes({"b = 1"}, "v = a t + b") == Texts{"b stays 1"});
    CHECK(notes({"b = 1", "c = 2"}, "v = a t + b c") == Texts{"b = 1 and c = 2 stay as they are"});
    CHECK(notes({"w = 3 + 4i"}, "v = a t + |w|") == Texts{"w stays 3 + 4i"});
    // Nobody looks for a list or a matrix.
    CHECK(notes({"L = [1, 2]"}, "v = a t + mean(L)").empty());
    CHECK(notes({"A = [1, 2; 3, 5]", "c = 2"}, "v = a t + c det(A)") == Texts{"c stays 2"});
}

TEST_CASE("Fit line: columns that are calculated") {
    // The residuals, and the values of the curve
    const Sheet sheet = below(
        {{"t", "0 1 2 3"}, {"v", "1 3.1 4.9 7.2"}, {"v - v(t)", ""}, {"v(t)", ""}, {"p = v^2", ""}},
        {"v = m t + b", "p = q t"});
    const calc::sheet::Table& table = sheet.tables()[0];
    const auto cells = [&table](std::size_t column) {
        Texts texts;
        for (std::size_t row = 0; row < table.rows(); ++row) {
            texts.push_back(table.cell(column, row).text);
        }
        return texts;
    };
    CHECK(found(sheet.lines()[1]) == "m = 2.04; b = 0.99; R² 0.998; r 0.999");
    CHECK(cells(2) == Texts{"0.01", "0.07", "−0.17", "0.09"});
    CHECK(cells(3) == Texts{"0.99", "3.03", "5.07", "7.11"});
    CHECK(found(sheet.lines()[2]) == "q = 15.225; R² 0.9247");
    // 1/u and 1/v as columns: a straight line shows 1/f.
    const Columns lens = {{"u", "20 25 30 40 50 60"},
                          {"v", "60 37.5 30 24 21.43 20"},
                          {"p = 1/u", ""},
                          {"q = 1/v", ""}};
    CHECK(found(lens, "q = m p + c") ==
          "m = -0.999958379; c = 0.06666486487; R² 0.999999992; r −0.999999996");
    // A column cannot be made from the fit to it.
    const Sheet circle = below({{"t", "0 1 2"}, {"w = 2 v(t)", ""}}, {"w = m t"});
    CHECK(circle.lines()[1].kind != LineKind::Curve);
}

TEST_CASE("Fit line: columns with only a formula at their top") {
    // As they are pasted from a spreadsheet: their numbers are typed.
    const Columns falling = {{"t^2 (s²)", "0 1 4 9"}, {"s (m)", "0.1 4.9 19.6 44.1"}};
    CHECK(found(falling, "s = m t^2 + b") == "m = 4.892857143; b = 0.05; R² 0.999996; r 0.999998");
    CHECK(found(falling, "s = 1/2 g t^2 + b") ==
          "g = 9.785714286; b = 0.05; R² 0.999996; r 0.999998");
    CHECK(copied(falling, "s = m t^2 + b") == "s = 4.892857143t^2 + 0.05");
    CHECK(found({{"t", "0 1 2 3"}, {"v^2", "0 4.9 9.8 14.7"}}, "v^2 = 2a t") == "a = 2.45; R² 1");
    CHECK(found({{"1/u", "0.05 0.04 0.0333 0.025"}, {"1/v", "0.0167 0.0267 0.0333 0.0417"}},
                "1/v = 1/f - 1/u") == "f = 14.99812523; R² 0.99998");
    CHECK(found({{"1/u", "0.05 0.04 0.0333 0.025"}, {"1/v", "0.0167 0.0267 0.0333 0.0417"}},
                "1/v + 1/u = 1/f") == "f = 14.99812523");
    // The heading of the residuals and other lines call them the same.
    const Sheet sheet = below({{"t^2", "0 1 4 9"}, {"s", "0.1 4.9 19.6 44.1"}, {"s - s(t^2)", ""}},
                              {"s = m t^2 + b", "s(4)"});
    CHECK(sheet.lines()[1].fit->residuals == "s - s(t^2)");
    CHECK(sheet.tables()[0].cell(2, 0).text == "0.05");
    CHECK(sheet.lines()[2].result_text == "19.62142857");
    // The x of a line is no such column and no letter to look for, so this is a curve.
    const Sheet curve = below({{"3x", "0 1"}, {"y'", ""}}, {"y = (x^2)'"});
    CHECK(curve.lines()[1].kind == LineKind::Curve);
    CHECK(curve.tables()[0].cell(1, 0).text == "2");
}

TEST_CASE("Fit line: curves of formulas that are solved for the column") {
    const Sheet pendulum = below(kPendulum, {"T^2 = k L", "T(2)"});
    CHECK(pendulum.lines()[1].name == "T");
    CHECK(pendulum.lines()[2].result_text == "2.836777942");
    CHECK(pendulum.lines()[1].fit->residuals == "T^2 - k L");
    const Sheet lens = below(kLens, {"1/v = 1/f - 1/u"});
    CHECK_THAT(lens.value_at(1, 30), WithinRel(1 / (1 / 15.00011666 - 1.0 / 30), 1e-9));
    CHECK(lens.lines()[1].fit->copied == "1/v = 0.06666614818 - 1/u");
    const Sheet boyle = below({{"P", "1 2 4"}, {"V", "8 4 2"}}, {"P V = k"});
    CHECK(boyle.value_at(1, 16) == 0.5);
    const Sheet below_0 = below({{"t", "1 2 3"}, {"x", "-1 -1.4 -1.7"}}, {"x^2 = k t"});
    CHECK(below_0.value_at(1, 4) < -1.9);  // the root of the points, not the other one
    // The first column has a formula with a letter that has its value further down, or none.
    const Columns over_p = {{"p = k/u", ""}, {"u", "1 2 4"}, {"T", "2 4 8"}};
    const Sheet later = below(over_p, {"T = a u", "k = 3", "T(3)"});
    CHECK(later.lines()[3].result_text == "2");
    const Line none = below(over_p, {"T = a u"}).lines()[1];
    CHECK(none.result_text == "a = 2");
    CHECK_FALSE(none.has_curve());
    CHECK(plain(none.fit->notes.at(0)).starts_with("No curve, because the graph has p to the"));

    // Without a curve: y uses the values of two columns.
    const Columns gas = {{"n", "1 2 3 4"}, {"T", "300 310 290 305"}, {"p", "3 6.2 8.7 12.2"}};
    const Sheet two = below(gas, {"p = k n T"});
    CHECK(two.lines()[1].kind == LineKind::Fit);
    CHECK(two.lines()[1].result_text == "k = 0.01");
    CHECK_FALSE(two.lines()[1].has_curve());
    REQUIRE(two.lines()[1].fit->notes.size() == 1);
    CHECK(two.lines()[1].fit->notes[0].starts_with("No curve"));
    CHECK(two.lines()[1].fit->residuals == "p - k n T");
}

TEST_CASE("Fit line: rows without a number") {
    const Columns gaps = {{"t", "0 1 2 _ 4 5"}, {"v", "1 3 _ 9 9 n/a"}};
    const Sheet sheet = below(gaps, {"v = m t + b"});
    CHECK(sheet.lines()[1].fit->points == 3);
    CHECK(sheet.lines()[1].result_text == "m = 2; b = 1");
    CHECK(sheet.lines()[1].fit->notes.empty());

    CHECK(notes(kShort, "v = a ln(t) + b") ==
          Texts{"Row 1 is left out, because ln(t) has no value there"});
    CHECK(found(kShort, "v = a ln(t) + b") == "a = 3.609747746; b = 2.910733432; R² 0.9522");
    CHECK(notes(kShort, "v = a/t + b") ==
          Texts{"Row 1 is left out, because a/t has no value there"});
    CHECK(notes({{"t", "-1 0 1 2 3"}, {"v", "1 2 3 4 5"}}, "v = a sqrt(t - 1) + b/t") ==
          Texts{"2 rows are left out, because √(t − 1) has no value there"});
    CHECK(notes({{"t", "1 2 3 4"}, {"v", "0 2 4 5"}}, "1/v = a/t + b") ==
          Texts{"Row 1 is left out, because 1/v has no value there"});
}

TEST_CASE("Fit line: why there are no numbers") {
    CHECK(found({{"t", ""}, {"v", ""}}, "v = m t + b") ==
          "The table has no numbers for t and v yet");
    CHECK(found({{"t", "1"}, {"v", "2"}}, "v = m t + b") == "m and b need at least 2 points");
    CHECK(found({{"t", "3 3 3"}, {"v", "1 2 3"}}, "v = m t + b") ==
          "m and b need at least 2 points with different t");
    CHECK(found({{"t", "0 1 2 3"}, {"V", "12 7.3 4.4 2.7"}}, "V = V0 e^(-t/(R C))") ==
          "No points can say what R and C are: other numbers give the same values");
    CHECK(found(kShort, "v = a + b") ==
          "No points can say what a and b are: other numbers give the same values");
    CHECK(found(kShort, "v = a sqrt(b t + c)") ==
          "No points can say what a, b and c are: other numbers give the same values");
    CHECK(found(kGrowth, "y = a e^(k x + c)") ==
          "No points can say what a and c are: other numbers give the same values");
    CHECK(found({{"t", "1 2 3 4"}, {"v", "5 5 5 5"}}, "v = a e^(k t) + c") ==
          "These points do not say what a, k and c are: other numbers fit just as well");
    CHECK(found(kGrowth, "y = a sin(b x + c) + d") ==
          "No numbers are the best: the larger they get, the better this fits");
    CHECK(found(kShort, "v = a ln(-t) + b") == "ln(−t) has no value for any of these points");
    CHECK(found({{"t", "-1 0 1 2"}, {"v", "1 2 5 11"}}, "v = a t^n") == "t^n needs t above 0");
    CHECK(found(kShort, "v = m t + v").starts_with("v is on both sides"));
    // The left side has to be a column.
    CHECK(found(kShort, "s = m t + b") == "s is not a column of a table");
    CHECK(below(kShort, {"s = 2t"}).lines()[1].kind == LineKind::List);
    CHECK(found(kShort, "a v = t") == "a has no value. A letter to look for goes after the =");
    CHECK(found(kShort, "V = m t + b") == "V is not a column of a table");
    CHECK(found(kShort, "2V = m t + b") == "V is not a column of a table");
    // The message waits until the cursor has left the line.
    const Sheet typing = below(kShort, {"v = m t +", "v = ", "v ~", "v = m sqrt("});
    for (std::size_t i = 1; i < typing.lines().size(); ++i) {
        INFO(typing.lines()[i].text);
        CHECK(typing.lines()[i].kind == LineKind::Unfinished);
        CHECK(typing.lines()[i].problem.can_wait);
    }
    // A name of the first column that is not that of the table can be put right.
    const Line x = below(kShort, {"v = m x + b"}).lines()[1];
    CHECK(x.problem.instead == "t");
    CHECK(found(x) == "x is not a column of this table");
    // Without a table, ~ says what it is for.
    CHECK(found(Sheet({"y ~ m x + b"}, AngleMode::Radians).lines()[0]) ==
          "~ fits a formula to a table, and there is no table yet");
}

TEST_CASE("Fit line: the graph calls the first column x") {
    // A line with t has a value for each number of the column. A button makes it a curve.
    const auto curve = [](const std::string& line) {
        const Line last = below(kTrolley, {"v = u + a t", line}).lines().back();
        INFO(line);
        CHECK(last.kind == LineKind::List);
        REQUIRE(last.note);
        CHECK(last.note->message.ends_with("numbers, one for each t"));
        CHECK(last.note->button == "Draw a Curve");
        return last.note->written;
    };
    CHECK(curve("v'(t)") == "v'(x)");
    CHECK(curve("v(t) - 2t") == "v(x) - 2x");
    CHECK(curve("s = 2t") == "s = 2x");
    const auto instead = [](const std::string& line) {
        const Line last = below(kTrolley, {"v = u + a t", line}).lines().back();
        INFO(line);
        CHECK(last.kind == LineKind::Unfinished);
        CHECK(plain(last.problem.message) == "t is a column of a table, so it has no single value");
        CHECK(last.problem.to == (last.problem.instead.empty() ? 0 : line.size()));
        return last.problem.instead;
    };
    CHECK(instead("y = v(t)^2") == "y = v(x)^2");
    CHECK(instead("∫(v(t), 0, t)") == "∫(v(t), 0, x)");
    // They would be no curves.
    CHECK_FALSE(below(kTrolley, {"v = u + a t", "t"}).lines().back().note);
    CHECK(instead("(t, v(t))") == "");
    CHECK(instead("f(x) = x t") == "");
    // It draws what it says.
    const Sheet sheet = below(kTrolley, {"v = u + a t", "v'(x)", "v(x) - 2x"});
    CHECK(sheet.lines()[2].has_curve());
    CHECK(sheet.lines()[3].has_curve());
}

TEST_CASE("Fit line: without R²") {
    CHECK(notes({{"t", "1 2 3"}, {"p", "3 3 3"}}, "p = m t + b") ==
          Texts{"There is no R², because p is the same for all the points"});
    CHECK(notes(kShort, "v = c") == Texts{"c is the mean of v, so there is no R²"});
    CHECK(found(kShort, "v = c") == "c = 4.05");
    CHECK(notes(kShort, "v = 2c") ==
          Texts{"There is no R², because the right side is the same for all the points"});
    CHECK(found(kShort, "v = 1/c") == "c = 0.2469135802");
}

TEST_CASE("Fit line: forms that these points do not have") {
    const auto unsuitable = [](const Columns& columns, const std::string& line) {
        return plain(below(columns, {line}).lines()[1].fit->unsuitable);
    };
    CHECK(unsuitable(kShort, "v = m t + b").empty());
    CHECK(unsuitable(kShort, "v = a ln(t) + b") == "needs t > 0");
    CHECK(unsuitable(kShort, "v = a/t + b") == "needs t ≠ 0");
    CHECK(unsuitable({{"t", "-1 0 1 2"}, {"v", "1 2 3 4"}}, "v = a sqrt(t) + b") == "needs t ≥ 0");
    CHECK(unsuitable({{"t", "-1 0 1 2"}, {"v", "1 2 5 11"}}, "v = a t^n") == "needs t > 0");
    CHECK(unsuitable({{"t", "0 1"}, {"v", "1 2"}}, "v = a t^2 + b t + c") == "needs 3 points");
    CHECK(unsuitable({{"t", "1 1"}, {"v", "1 2"}}, "v = m t + b") == "needs 2 different t");
    CHECK(unsuitable({{"t", ""}, {"v", ""}}, "v = m t + b") == "no numbers yet");
    CHECK(unsuitable(kGrowth, "y = a sin(b x + c) + d") == "no best fit");
    CHECK(unsuitable(kGrowth, "y = c/(1 + a e^(-k x))") == "no S shape");
    CHECK(notes(kGrowth, "y = c/(1 + a e^(-k x))") ==
          Texts{"This has no S shape, but a gap where 1 + ae^(−kx) is 0"});
    CHECK(unsuitable({{"t", "0 1 2 3 4 5"}, {"v", "1 3.1 4.9 7.2 9.1 10.8"}},
                     "v = a sin(b t + c) + d") == "less than ¼ wave");
    CHECK(unsuitable(kShort, "v = a t^-2 + b") == "needs t ≠ 0");
    CHECK(unsuitable({{"t", "-1 0 1 2"}, {"v", "1 2 3 4"}}, "v = a t^1.5 + b") == "needs t ≥ 0");
    const Columns waves = {{"t", "0 1 2 3 4 5 6 7 8 9 10 11 12"},
                           {"h", "2 3.9 5.2 5.9 5.3 3.8 2.1 0.2 -1.3 -1.9 -1.2 0.1 1.9"}};
    CHECK(unsuitable(waves, "h = a sin(b t + c) + d").empty());
}

TEST_CASE("Fit line: a copied formula gives the same curve") {
    const auto check = [](const Columns& columns, const std::string& line, double from, double to,
                          double precision = 1e-7) {
        INFO(line);
        const Sheet sheet = below(columns, {line});
        const std::string text = copied(columns, line);
        INFO(text);
        // Below the same table, and for x also without one
        std::vector<std::pair<Sheet, std::size_t>> again{{below(columns, {text}), 1}};
        if (columns[0].first == "x") again.emplace_back(Sheet({text}, AngleMode::Radians), 0);
        for (const auto& [other, i] : again) {
            REQUIRE(other.lines()[i].has_curve());
            for (int k = 0; k <= 20; ++k) {
                const double x = from + (to - from) * k / 20;
                CHECK_THAT(other.value_at(i, x), WithinRel(sheet.value_at(1, x), precision));
            }
        }
    };
    for (const char* line :
         {"y = m x + b", "y = a x^2 + b x + c", "y = a (x - h)^2 + k", "y = a b^x",
          "y = a e^(-k x)", "y = a e^(-x/T) + c", "y = a x^n", "y = a + b ln(x)", "y = a - b/x",
          "y = c/(1 + a e^(-k x))", "y = a |x - h| + k", "y = a (1/2)^(x/T)"}) {
        check(kGrowth, line, 1, 6);
    }
    // Numbers that are very small and very large. In b^1975 every digit of b counts, so there the
    // copy has more of them.
    const Columns people = {{"t", "1975 1980 1985 1990 1995 2000"},
                            {"P", "4.07 4.45 4.85 5.32 5.74 6.14"}};
    CHECK(found(people, "P = a b^t") == "a = 2.185020973e-14; b = 1.016779615; R² 0.9972");
    CHECK(copied(people, "P = a b^t") == "P = 2.18502097266e-14*1.01677961481^t");
    CHECK(copied(people, "P = m t + b") == "P = 0.08394285714t - 161.7414286");
    for (const char* line : {"P = a b^t", "P = a e^(k t)", "P = c/(1 + a e^(-k t))", "P = m t + b",
                             "P = a t^2 + b t + c", "P = a t^3 + b t^2 + c t + d"}) {
        check(people, line, 1975, 2000);
    }
    check(kPendulum, "T^2 = k L", 0.2, 1);
    check(kLens, "1/v = 1/f - 1/u", 20, 60);
}

TEST_CASE("Fit line: a list of formulas for a column") {
    const auto texts = [](const Columns& columns, const Texts& lines, std::size_t column = 1) {
        return below(columns, lines).fit_texts(0, column);
    };
    CHECK(texts(kShort, {}) == Texts{"v = m t + b", "v = k t", "v = a t^2 + b t + c",
                                     "v = a t^3 + b t^2 + c t + d", "v = a b^t", "v = a e^(k t)",
                                     "v = a e^(k t) + c", "v = a t^n", "v = a + b ln(t)",
                                     "v = a sin(b t + c) + d", "v = c/(1 + a e^(-k t))"});
    // Letters that have a value, or for which a line looks, or that are columns, get a number.
    CHECK(texts(kShort, {"m = 3"})[0] == "v = m1 t + b1");
    CHECK(texts(kShort, {"v = m t + b"})[2] == "v = a1 t^2 + b1 t + c1");
    CHECK(texts(kShort, {"a(x) = x"})[1] == "v = k t");
    CHECK(texts({{"m", "1 2"}, {"k", "1 2"}}, {})[0] == "k = m1 m + b1");
    CHECK(texts({{"m", "1 2"}, {"k", "1 2"}}, {})[1] == "k = k1 m");
    CHECK(texts({{"t^2", "1 2"}, {"s", "1 2"}}, {})[0] == "s = m (t^2) + b");
    CHECK(texts({{"1/u", "1 2"}, {"1/v", "1 2"}}, {})[8] == "1/v = a + b ln(1/u)");
    // None for the first column, and none for the values of a curve
    CHECK(texts(kShort, {}, 0).empty());
    CHECK(texts({{"x", "1 2"}, {"f(x)", ""}}, {"f(x) = x^2"}).empty());
    // Each of them is a line that fits this column.
    for (const Columns& columns :
         {kShort, kGrowth, kTea, kLens, Columns{{"t^2", "1 2 3 4 5"}, {"v^2", "3 5 8 9 12"}}}) {
        for (const std::string& text : texts(columns, {})) {
            INFO(text);
            const Line line = below(columns, {text}).lines()[1];
            REQUIRE(line.fit);
            CHECK(line.fit->column == 1);
            CHECK((line.has_curve() || !line.fit->unsuitable.empty()));
        }
    }
}

TEST_CASE("Fit line: many rows, and a formula that takes long") {
    Columns many = {{"x", ""}, {"y", ""}};
    for (int i = 0; i < 2000; ++i) {
        many[0].second += std::to_string(i) + " ";
        many[1].second += std::to_string(3 * i + i % 2) + " ";
    }
    const Sheet sheet = below(many, {"y = m x + b"});
    CHECK(sheet.lines()[1].fit->points == 2000);
    CHECK(sheet.lines()[1].fit->r_text.starts_with("0.99999"));
    std::string long_formula = "v = a";
    for (int i = 10; i < 80; ++i) long_formula += "+sin(" + std::to_string(i) + "a t)";
    CHECK(found(kShort, long_formula) == "This takes too long to calculate");
}

TEST_CASE("Fit line: in the C interface") {
    const CalcTypedColumn columns[] = {
        {.heading = "x", .cells = "1\n2\n3\n4\n5\n6"},
        {.heading = "y", .cells = "5.1\n7.4\n9.2\n14.8\n18.1\n29.6"}};
    CalcTable* const table = calc_table_create(columns, std::size(columns), nullptr);
    const CalcPlacedTable placed[] = {{.line = 0, .table = table}};
    const char* const texts[] = {"", "y = a b^x", "y = m x + b", "y = c + s", "x + 1"};
    CalcLineChoice choices[std::size(texts)] = {};
    CalcSheet* const sheet =
        calc_sheet_create(texts, std::size(texts), false, placed, std::size(placed), choices);
    const CalcLine line = calc_sheet_line(sheet, 1);
    REQUIRE(line.fit != nullptr);
    CHECK(line.kind == CalcLineCurve);
    CHECK(line.row_count == 2);
    CHECK((line.letter_count == 2 && line.letters[1] == std::string("b")));
    CHECK((line.fit->table == 0 && line.fit->has_column && line.fit->column == 1));
    CHECK(line.fit->points == 6);
    CHECK(line.fit->r_squared_text == std::string("0.9889"));
    CHECK(line.fit->r_text == std::string());
    CHECK((line.fit->of_ln && line.fit->has_choice));
    CHECK(line.fit->y->text == std::string("y"));
    CHECK(line.fit->ln_y != nullptr);
    CHECK(line.fit->copied == std::string("y = 3.583120452*1.407011915^x"));
    CHECK(line.fit->label != nullptr);
    CHECK(line.fit->residuals != std::string());
    CHECK(line.fit->note_count == 0);
    const CalcLine straight = calc_sheet_line(sheet, 2);
    CHECK(straight.fit->ln_y == nullptr);
    CHECK(straight.fit->r_text == std::string("0.9496"));
    const CalcLine none = calc_sheet_line(sheet, 3);
    CHECK(none.kind == CalcLineUnfinished);
    CHECK(none.fit->label == nullptr);
    CHECK(none.fit->copied == std::string());
    CHECK(calc_sheet_line(sheet, 4).fit == nullptr);
    std::size_t count = 0;
    const char* const* list = calc_sheet_fit_texts(sheet, 0, 1, &count);
    REQUIRE(count == 11);
    CHECK(list[1] == std::string("y = k x"));
    calc_sheet_fit_texts(sheet, 0, 0, &count);
    CHECK(count == 0);
    calc_sheet_destroy(sheet);

    choices[1].fitted_itself = true;
    CalcSheet* const other =
        calc_sheet_create(texts, std::size(texts), false, placed, std::size(placed), choices);
    CHECK_FALSE(calc_sheet_line(other, 1).fit->of_ln);
    calc_sheet_destroy(other);
    calc_table_destroy(table);
}

TEST_CASE("Fit line: names that are offered while one is typed") {
    const Columns motion = {{"time", "1 2 3"}, {"velocity", "1 3 5"}, {"theta", "1 2 3"}};
    const auto offered = [&](const Texts& lines) {
        const Sheet sheet = below(motion, lines);
        const std::size_t i = lines.size();
        calc::sheet::Editor editor("", sheet.names(i), sheet.lines()[i].parameter);
        for (const char key : lines.back()) editor.type(std::string(1, key));
        Texts names;
        for (const auto& name : completions(sheet, i, editor).names) {
            names.push_back(name.name + (name.detail.empty() ? "" : " " + name.detail));
        }
        return names;
    };
    CHECK(offered({"ve"}) == Texts{"velocity Column"});
    CHECK(offered({"1/ve"}) == Texts{"velocity Column"});
    CHECK(offered({"velocity = m ti"}) == Texts{"time"});
    CHECK(offered({"velocity = m th"}) == Texts{"θ Column"});
    CHECK(offered({"u = ve"}).empty());  // u is no column, so there is nothing to fit
    // The letters of a fit have a value for the other lines.
    CHECK(offered({"velocity = speed time + offset", "sp"}) == Texts{"speed 2"});
    CHECK(offered({"velocity = speed time + offset", "of"}) == Texts{"offset -1"});
}
