// The headings of the columns of a table (docs/07-mac-app.md, section 3, step 22).
#include <catch2/catch_test_macros.hpp>
#include <format>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "calc/sheet/heading.hpp"

namespace {

using calc::sheet::Heading;
using calc::sheet::Names;

// "name|formula|note" of a heading beside the columns `others`, in a sheet that defines `sheet`.
std::string read(const std::string& text, bool typed = false,
                 const std::set<std::string>& others = {}, const Names& sheet = {}) {
    const Heading heading = calc::sheet::read_heading(text, typed, others, sheet);
    return std::format("{}|{}|{}", heading.name, heading.formula, heading.note);
}

std::vector<std::string> proper(const std::vector<std::string>& texts, bool typed = true) {
    std::vector<calc::sheet::NewHeading> headings;
    for (const std::string& text : texts) headings.push_back({.text = text, .typed = typed});
    std::vector<std::string> proper;
    for (const auto& heading : calc::sheet::proper_headings(headings, {})) {
        proper.push_back(heading.text);
    }
    return proper;
}

}  // namespace

TEST_CASE("Table: what is a unit") {
    for (const std::string unit :
         {"s",     "m/s", "m/s^2", "m s⁻¹", "m s^-1",   "kg·m/s²", "°C",    "%",  "Ω",
          "kΩ",    "μA",  "µm",    "1/cm",  "10^3 kg",  "10³ kg",  "cm^2",  "V",  "kPa",
          "mol/L", "$",   "min",   "N m",   "J/(kg K)", "×10⁻³ m", "rad/s", "nm", "MeV"}) {
        CAPTURE(unit);
        CHECK(calc::sheet::is_unit(unit));
    }
    for (const std::string text :
         {"x", "t", "v", "x+1", "u", "", "2", "a", "θ", "距离", "xm", "R", "f(x)", "n", "s,m"}) {
        CAPTURE(text);
        CHECK_FALSE(calc::sheet::is_unit(text));
    }
}

TEST_CASE("Table: units are shown with raised digits") {
    CHECK(calc::sheet::with_raised_digits("(m/s^2)") == "(m/s²)");
    CHECK(calc::sheet::with_raised_digits("/ m s^-1") == "/ m s⁻¹");
    CHECK(calc::sheet::with_raised_digits("(10^−12 F)") == "(10⁻¹² F)");
    CHECK(calc::sheet::with_raised_digits("(m s⁻¹)") == "(m s⁻¹)");
    CHECK(calc::sheet::with_raised_digits("2^") == "2^");
    CHECK(calc::sheet::with_raised_digits("2^-") == "2^-");
    CHECK(calc::sheet::with_raised_digits("m^n") == "m^n");
    CHECK(calc::sheet::with_raised_digits("") == "");
}

// The names at the ends of the axes of the graph (step 24)
TEST_CASE("Graph: the name of an axis is set like a formula, and its unit is not") {
    for (const auto& [text, latex] : std::vector<std::pair<std::string, std::string>>{
             {"x", "x"},
             {"  t  ", "t"},
             {"t (s)", R"(t\operatorname{ (s)})"},
             {"t(s)", R"(t\operatorname{ (s)})"},
             {"t（s）", R"(t\operatorname{ (s)})"},
             {"v_0 [m/s]", R"(v_{0}\operatorname{ [m/s]})"},
             {"v0 (m/s^2)", R"(v_{0}\operatorname{ (m/s²)})"},
             {"v / (m/s)", R"(v\operatorname{ / (m/s)})"},
             {"v / m s^-1", R"(v\operatorname{ / m s⁻¹})"},
             {"t/s", R"(t\operatorname{/s})"},
             {"theta (rad)", R"(\theta\operatorname{ (rad)})"},
             {"T^2", "T^{2}"},
             {"T^2 (s^2)", R"(T^{2}\operatorname{ (s²)})"},
             {"1/u (1/cm)", R"(1/u\operatorname{ (1/cm)})"},
             {"1/T", "1/T"},
             {"f(x)", "f(x)"},
             {"h(t) (m)", R"(h(t)\operatorname{ (m)})"},
             {"x + 1", "x + 1"},
             {"v (car)", R"(v\operatorname{ (car)})"},
             {"P(X = x)", "P(X = x)"},
             {"Ek (J)", R"(\mathit{Ek}\operatorname{ (J)})"},
             // Words, with a unit or without one
             {"Height (m)", R"(\operatorname{Height (m)})"},
             {"Distance from the wall / cm", R"(\operatorname{Distance from the wall / cm})"},
             {"t in seconds", R"(\operatorname{t in seconds})"},
             {"% of people", R"(\operatorname{\% of people})"},
             {"高度 (m)", R"(\operatorname{高度 (m)})"},
             {"高度", R"(\operatorname{高度})"},
             {"(m)", R"(\operatorname{(m)})"},
             {"(", R"(\operatorname{(})"},
             {"2020", R"(\operatorname{2020})"},
             {"", R"(\operatorname{})"},
         }) {
        CAPTURE(text);
        CHECK(calc::sheet::latex(calc::sheet::axis_name(text)) == latex);
    }
}

TEST_CASE("Table: a heading is a name with a unit, a formula or words") {
    CHECK(read("t") == "t||");
    CHECK(read("  t  ") == "t||");
    CHECK(read("t (s)") == "t||(s)");
    CHECK(read("t(s)") == "t||(s)");
    CHECK(read("t（s）") == "t||(s)");
    CHECK(read("t [s]") == "t||[s]");
    CHECK(read("t / s") == "t||/ s");
    CHECK(read("v / (m/s)") == "v||/ (m/s)");
    CHECK(read("v / m s^-1") == "v||/ m s^-1");
    CHECK(read("T / °C") == "T||/ °C");
    CHECK(read("v_0 (m/s)") == "v0||(m/s)");
    CHECK(read("θ (°)") == "θ||(°)");
    CHECK(read("Length (cm)") == "Length||(cm)");
    CHECK(read("Trial (1)") == "Trial||(1)");
    CHECK(read("") == "||");
    // Words, which only people read.
    CHECK(read("Drop height (m)") == "||Drop height (m)");
    CHECK(read("Distance-time") == "||Distance-time");
    CHECK(read("时间 (s)") == "||时间 (s)");
    CHECK(read("% yield") == "||% yield");
    CHECK(read("sin") == "||sin");
    CHECK(read("e") == "||e");
    CHECK(read("y Drop height (m)") == "y||Drop height (m)");
    CHECK(read("y1 距离 (m)") == "y1||距离 (m)");
    CHECK(read("x Drop-height (m)", true) == "x||Drop-height (m)");

    const Names sheet{.variables = {"a", "m", "t"}, .functions = {"f", "T"}};
    const std::set<std::string> x{"x"};
    CHECK(read("f(x)", false, x, sheet) == "|f(x)|");
    CHECK(read("f(x) (cm)", false, x, sheet) == "|f(x)|(cm)");
    CHECK(read("f'(x)", false, x, sheet) == "|f'(x)|");
    CHECK(read("x^2", false, x, sheet) == "|x^2|");
    CHECK(read("a x", false, x, sheet) == "|a x|");
    CHECK(read("ax", false, x, sheet) == "|ax|");
    CHECK(read("a(x + 1)", false, x, sheet) == "|a(x + 1)|");
    CHECK(read("p = 1/x", false, x, sheet) == "p|1/x|");
    CHECK(read("p = 1/x (1/cm)", false, x, sheet) == "p|1/x|(1/cm)");
    CHECK(read("p (1/cm) = 1/x", false, x, sheet) == "p|1/x|(1/cm)");
    CHECK(read("p = x", false, x, sheet) == "p|x|");
    CHECK(read("ln(x)", false, x, sheet) == "|ln(x)|");
    CHECK(read("sin x", false, x, sheet) == "|sin x|");
    // T is a function, and t and m are variables, but these are units.
    CHECK(read("T (K)", false, x, sheet) == "T||(K)");
    CHECK(read("t (s)", false, x, sheet) == "t||(s)");
    CHECK(read("d (m)", false, x, sheet) == "d||(m)");
    // A name that nothing defines: the column says so.
    CHECK(read("k x", false, x, sheet) == "|k x|");
    CHECK(read("1/q", false, x, sheet) == "|1/q|");
    CHECK(read("g(x)", false, x, sheet) == "|g(x)|");
    CHECK(read("ln(q)", false, x, sheet) == "|ln(q)|");
    CHECK(read("2q", false, x, sheet) == "|2q|");
    // The number of a trial or a year, but 2pi is one that nobody would write above a column.
    CHECK(read("2020", false, x, sheet) == "||2020");
    CHECK(read("2nd trial", false, x, sheet) == "||2nd trial");
    CHECK(read("2pi", false, x, sheet) == "|2pi|");
    CHECK(read("c = 5", false, x, sheet) == "c|5|");
    Names with_y = sheet;
    with_y.y = true;
    CHECK(read("y(x)", false, x, with_y) == "|y(x)|");
    CHECK(read("y(x)", false, x, sheet) == "|y(x)|");
    CHECK(read("y'", false, x, with_y) == "|y'|");
}

TEST_CASE("Table: a heading beside columns with the names of units") {
    const std::set<std::string> motion{"s", "m", "v", "t"};
    CHECK(read("T (s)", false, motion) == "T||(s)");
    CHECK(read("T(s)", false, motion) == "T||(s)");
    CHECK(read("F / m", false, motion) == "F||/ m");
    CHECK(read("v/t", false, motion) == "|v/t|");
    CHECK(read("s/m", false, motion) == "|s/m|");
    CHECK(read("v t", false, motion) == "|v t|");
    CHECK(read("vt", false, motion) == "|vt|");
    CHECK(read("v^2 (m^2/s^2)", false, motion) == "|v^2|(m^2/s^2)");
    CHECK(read("1/v (s/m)", false, motion) == "|1/v|(s/m)");
    CHECK(read("v^2 / m^2 s^-2", false, {"v"}) == "|v^2|/ m^2 s^-2");
    const Names sheet{.functions = {"f"}};
    CHECK(read("f(h)", false, {"h"}, sheet) == "|f(h)|");
    CHECK(read("f(h)", false, {}, sheet) == "f||(h)");
}

TEST_CASE("Table: a heading above numbers that were typed says only what they are") {
    CHECK(read("T^2 (s^2)", true) == "|T^2|(s^2)");
    CHECK(read("T² (s²)", true, {"T"}) == "|T²|(s²)");
    CHECK(read("1/u", true, {"u"}) == "|1/u|");
    CHECK(read("ln(V)", true) == "|ln(V)|");
    CHECK(read("vt", true, {"v", "t"}) == "vt||");
    CHECK(read("F / m", true, {"F", "m"}) == "F||/ m");
    CHECK(read("p = 1/u", true, {"u"}) == "p||= 1/u");
    CHECK(read("2020", true) == "||2020");
}

TEST_CASE("Table: every column gets a name") {
    using Texts = std::vector<std::string>;
    CHECK(proper({"", ""}) == Texts{"x", "y"});
    CHECK(proper({"", "", ""}) == Texts{"x", "y1", "y2"});
    CHECK(proper({"t (s)", ""}) == Texts{"t (s)", "y"});
    CHECK(proper({"t", "y", ""}) == Texts{"t", "y", "y2"});
    CHECK(proper({"", "x"}) == Texts{"x2", "x"});
    CHECK(proper({"时间 (s)", "Drop height (m)"}) == Texts{"x 时间 (s)", "y Drop height (m)"});
    CHECK(proper({"Year", "2020", "2021"}) == Texts{"Year", "y1 2020", "y2 2021"});
    CHECK(proper({"t", "T (K)", "T (K)", "T (K)"}) == Texts{"t", "T1 (K)", "T2 (K)", "T3 (K)"});
    CHECK(proper({"T1", "T1"}) == Texts{"T1", "T2"});
    CHECK(proper({"T (s)", "T^2 (s^2)"}) == Texts{"T (s)", "T^2 (s^2)"});
    CHECK(proper({"x", "x^2"}, false) == Texts{"x", "x^2"});
    // They stay as they are the next time.
    const Texts once = proper({"时间 (s)", "Drop height (m)", "", "T", "T", "1/T"});
    CHECK(once == Texts{"x 时间 (s)", "y1 Drop height (m)", "y2", "T1", "T2", "1/T"});
    CHECK(proper(once) == once);
    // Only a column that is new gets another name.
    const auto beside = calc::sheet::proper_headings({{"T", true, true}, {"T", true, false}}, {});
    CHECK(beside[0].text == "T2");
    CHECK(beside[1].text == "T");
    // They are read beside each other, once they have their names.
    const auto read = calc::sheet::proper_headings({{"", true}, {"", true}, {"xy", false}}, {});
    CHECK(read[2].text == "xy");
    CHECK(read[2].heading.formula == "xy");
}
