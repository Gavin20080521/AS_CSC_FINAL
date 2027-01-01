// Tables between the lines of a sheet (docs/07-mac-app.md, section 3, step 22).
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <cstddef>
#include <format>
#include <functional>
#include <iterator>
#include <memory>
#include <optional>
#include <random>
#include <string>
#include <vector>

#include "calc/sheet/sheet.hpp"
#include "calc/sheet/table.hpp"
#include "calc_sheet.h"
#include "seed.hpp"

namespace {

using calc::expr::AngleMode;
using calc::sheet::CellKind;
using calc::sheet::ColumnKind;
using calc::sheet::Line;
using calc::sheet::LineKind;
using calc::sheet::PlacedTable;
using calc::sheet::Sheet;
using calc::sheet::Table;
using calc::sheet::TypedColumn;
using calc::sheet::TypedSteps;
using calc::sheet::TypedTable;
using Texts = std::vector<std::string>;

// A sheet with one table behind its lines.
Sheet sheet_with(Texts lines, std::vector<TypedColumn> columns,
                 std::optional<TypedSteps> steps = {}, AngleMode angle_mode = AngleMode::Radians) {
    lines.push_back("");
    const auto typed = std::make_shared<const TypedTable>(std::move(columns), std::move(steps));
    return Sheet(lines, angle_mode, {{.line = lines.size() - 1, .typed = typed}});
}

Texts texts_of(const Table& table, std::size_t column) {
    Texts texts;
    for (std::size_t row = 0; row < table.rows(); ++row) {
        texts.push_back(table.cell(column, row).text);
    }
    return texts;
}

const std::string& problem_of(const Table& table, std::size_t column) {
    return table.columns()[column].problem.message;
}

}  // namespace

TEST_CASE("Table: the values of a curve") {
    const Sheet sheet = sheet_with({"f(x) = x^2 - 4"}, {{"x"}, {"f(x)"}, {"f'(x)"}, {"1/x"}},
                                   TypedSteps{"-2", "2", "1"});
    REQUIRE(sheet.tables().size() == 1);
    const Table& table = sheet.tables()[0];
    CHECK(table.line() == 1);
    CHECK(table.rows() == 5);
    CHECK(table.columns()[0].kind == ColumnKind::Steps);
    CHECK(table.columns()[1].kind == ColumnKind::Calculated);
    CHECK(table.columns()[1].name.empty());
    CHECK(texts_of(table, 0) == Texts{"−2", "−1", "0", "1", "2"});
    CHECK(texts_of(table, 1) == Texts{"0", "−3", "−4", "−3", "0"});
    CHECK(texts_of(table, 2) == Texts{"−4", "−2", "0", "2", "4"});
    CHECK(texts_of(table, 3) == Texts{"−0.5", "−1", "—", "1", "0.5"});
    CHECK(table.cell(3, 0).behind == 2);
    CHECK(table.cell(3, 1).behind == 0);
    CHECK(table.extent(3).before == 2);
    CHECK(table.extent(3).behind == 2);
    CHECK(table.cell(3, 2).kind == CellKind::NoValue);
    CHECK(table.detail(3, 2).problem.message == "Division by zero, because x is 0");
    CHECK(table.detail(1, 0).text == "f(−2) = 0");
    CHECK(table.detail(2, 1).text == "f′(−1) = −2");
    CHECK(table.detail(3, 4).text == "1/2 = 0.5");
    CHECK(table.copied(3, 4) == "0.5");
    CHECK(table.copied(3, 2).empty());
    // The curve is on the graph already.
    for (const auto& column : table.columns()) CHECK_FALSE(column.plotted);
}

TEST_CASE("Table: the x of a curve are exact") {
    const Sheet sheet =
        sheet_with({"f(x) = sin(x)"}, {{"x"}, {"f(x)"}}, TypedSteps{"0", "2pi", "pi/6"});
    const Table& table = sheet.tables()[0];
    CHECK(sheet.uses_angles());
    CHECK(table.rows() == 13);
    CHECK(table.cell(0, 2).text == "π/3");
    CHECK(table.cell(1, 2).text == "0.866025");
    CHECK(table.cell(1, 6).text == "0");
    CHECK(table.detail(1, 2).text == "f(π/3) = √3/2 ≈ 0.8660254038");
    CHECK(table.detail(1, 2).copies == Texts{"√3/2", "0.8660254038"});
    CHECK(table.detail(0, 2).text == "π/3 ≈ 1.047197551");
    CHECK(table.detail(0, 0).text.empty());
    CHECK(table.copied(0, 2) == "1.047197551");

    const Sheet thirds = sheet_with({}, {{"x"}, {"3x"}}, TypedSteps{"-1", "1", "1/3"});
    CHECK(texts_of(thirds.tables()[0], 0) == Texts{"−1", "−2/3", "−1/3", "0", "1/3", "2/3", "1"});
    CHECK(texts_of(thirds.tables()[0], 1) == Texts{"−3", "−2", "−1", "0", "1", "2", "3"});
    const Sheet tenths = sheet_with({}, {{"x"}, {"x^2"}}, TypedSteps{"-0.1", "0.2", "0.1"});
    CHECK(texts_of(tenths.tables()[0], 0) == Texts{"−0.1", "0", "0.1", "0.2"});
    CHECK(texts_of(tenths.tables()[0], 1) == Texts{"0.01", "0", "0.01", "0.04"});
    CHECK(tenths.tables()[0].detail(1, 3).text == "0.2² = 0.04");

    const Sheet degrees = sheet_with({"f(x) = sin(x)"}, {{"x"}, {"f(x)"}},
                                     TypedSteps{"0", "360", "30"}, AngleMode::Degrees);
    CHECK(degrees.tables()[0].cell(1, 1).text == "0.5");
    CHECK(degrees.tables()[0].cell(1, 12).text == "0");
}

TEST_CASE("Table: steps that make no table say why") {
    const auto problem = [](TypedSteps steps) {
        const Sheet sheet = sheet_with({"a = 2"}, {{"x"}, {"x^2"}}, std::move(steps));
        const Table& table = sheet.tables()[0];
        CHECK(table.rows() == 0);
        return problem_of(table, 0);
    };
    CHECK(problem({"0", "10", "0"}) == "The step cannot be 0");
    CHECK(problem({"0", "10", ""}) == "Fill in the empty box");
    CHECK(problem({"0", "b", "1"}) == "b is not defined");
    CHECK(problem({"0", "1", "0.00001"}).starts_with("Too many rows: a table has at most 10000"));
    CHECK(problem({"0", "x", "1"}) == "x has no value here");
    // The names of the sheet are fine, and so is a step in the other direction.
    const Sheet sheet = sheet_with({"a = 2"}, {{"x"}, {"x^2"}}, TypedSteps{"a", "0", "a/2"});
    CHECK(texts_of(sheet.tables()[0], 1) == Texts{"4", "1", "0"});
}

TEST_CASE("Table: typed columns, and columns calculated from them") {
    const Sheet sheet = sheet_with({"a = 3"}, {{"t (s)", {"0", "0.5", "1", "pi/2", "a + 1"}},
                                               {"v / (m/s)", {"0.31", "1.22", "", "−2.50", "1e5"}},
                                               {"v^2 (m^2/s^2)"},
                                               {"p = 1/t"},
                                               {"p v"},
                                               {"a t"}});
    const Table& table = sheet.tables()[0];
    CHECK(table.columns()[0].name == "t");
    CHECK(table.columns()[0].note == "(s)");
    CHECK(table.columns()[1].name == "v");
    CHECK(table.columns()[2].kind == ColumnKind::Calculated);
    CHECK(table.columns()[2].note == "(m^2/s^2)");
    CHECK(latex(table.columns()[2].formula) == "v^{2}");
    CHECK(latex(table.columns()[3].formula) == "p = 1/t");
    CHECK(texts_of(table, 0) == Texts{"0", "0.5", "1", "π/2", "a + 1"});
    CHECK(texts_of(table, 1) == Texts{"0.31", "1.22", "", "−2.50", "1×10⁵"});
    CHECK(table.values(0)[3] == Catch::Approx(1.5707963267948966));
    CHECK(table.values(0)[4] == 4);
    CHECK(table.cell(1, 0).behind == 3);
    CHECK(texts_of(table, 2) == Texts{"0.096", "1.488", "", "6.25", "1×10¹⁰"});
    CHECK(texts_of(table, 3) == Texts{"—", "2", "1", "0.63662", "0.25"});
    CHECK(texts_of(table, 4) == Texts{"—", "2.44", "", "−1.592", "25000"});
    CHECK(table.detail(2, 1).text == "1.22² = 1.4884");
    CHECK(table.detail(2, 3).text == "(−2.50)² = 6.25");
    CHECK(table.detail(3, 1).text == "p = 1/0.5 = 2");
    CHECK(table.detail(4, 0).problem.message == "p has no value in this row");
    CHECK(table.detail(4, 1).text == "2 · 1.22 = 2.44");
    CHECK(table.detail(0, 3).text == "π/2 ≈ 1.570796327");
    CHECK(table.detail(0, 4).text == "a + 1 = 4");
    CHECK(table.detail(0, 1).text.empty());
    CHECK(table.detail(5, 4).text == "a(a + 1) = 12");
    CHECK(table.copied(1, 3) == "-2.50");
    CHECK(table.copied(0, 3) == "1.570796327");
    // What comes from the first column alone says nothing new.
    CHECK_FALSE(table.columns()[0].plotted);
    CHECK(table.columns()[1].plotted);
    CHECK(table.columns()[2].plotted);
    CHECK_FALSE(table.columns()[3].plotted);
    CHECK(table.columns()[4].plotted);
    CHECK_FALSE(table.columns()[5].plotted);
}

TEST_CASE("Table: the numbers of a column are written so that all of them can be read") {
    using calc::sheet::table_number;
    CHECK(table_number(0.5, 7) == "0.5");
    CHECK(table_number(-2, 7) == "−2");
    CHECK(table_number(0.1 + 0.2, 7) == "0.3");
    CHECK(table_number(1.0005, 3) == "1.001");
    CHECK(table_number(0.006737947, 4) == "0.0067");
    CHECK(table_number(4.53999e-5, 4) == "4.54×10⁻⁵");
    CHECK(table_number(-1.23456e-9, 7) == "−1.235×10⁻⁹");
    CHECK(table_number(2.5e-5, 7) == "0.000025");
    CHECK(table_number(0.0005, 4) == "0.0005");
    CHECK(table_number(1073741824, 3) == "1073741824");
    CHECK(table_number(1e12, 3) == "1×10¹²");
    CHECK(table_number(12345678.9, 3) == "1.234568×10⁷");
    CHECK(table_number(0, 3) == "0");
}

TEST_CASE("Table: cells that are no numbers") {
    const Sheet sheet =
        sheet_with({}, {{"x", {"1", "2", "3", "4", "5", "6"}},
                        {"y", {"1.5", "abc", "n/a", "1/0", "2024-01-05", "1,5"}},
                        {"planet", {"Mercury", "Venus", "Earth", "", "Trial 1", "2024-01-05"}}});
    const Table& table = sheet.tables()[0];
    CHECK(table.cell(1, 1).kind == CellKind::Wrong);
    CHECK(table.detail(1, 1).problem.message == "abc is not a number");
    CHECK(table.cell(1, 2).kind == CellKind::Word);
    CHECK(table.detail(1, 2).problem.message.empty());
    CHECK(table.detail(1, 3).problem.message == "Division by zero");
    CHECK(table.detail(1, 4).problem.message == "Dates and times cannot be calculated with yet");
    CHECK(table.detail(1, 5).problem.instead == "1.5");
    CHECK(std::isnan(table.values(1)[1]));
    CHECK(table.columns()[1].plotted);
    CHECK(table.columns()[2].kind == ColumnKind::Words);
    CHECK_FALSE(table.columns()[2].plotted);
    CHECK(table.cell(2, 0).kind == CellKind::Word);
    CHECK(table.cell(2, 0).text == "Mercury");
    CHECK(table.copied(2, 0) == "Mercury");
}

TEST_CASE("Table: its names are only for its own columns") {
    // The x, the t and the f of the sheet are something else.
    const Sheet sheet = sheet_with({"t = 100", "f(t) = t + 1", "y = x^3"}, {{"t", {"1", "2"}},
                                                                            {"f", {"5", "6"}},
                                                                            {"t f"},
                                                                            {"f(t)"},
                                                                            {"y(t)"},
                                                                            {"y'"},
                                                                            {"(t^2)'"},
                                                                            {"2x"},
                                                                            {"2y"},
                                                                            {"y(2t)"}});
    const Table& table = sheet.tables()[0];
    CHECK(sheet.lines()[0].value == 100);
    CHECK(texts_of(table, 2) == Texts{"5", "12"});
    CHECK(texts_of(table, 3) == Texts{"2", "3"});
    CHECK(texts_of(table, 4) == Texts{"1", "8"});
    CHECK(texts_of(table, 5) == Texts{"3", "12"});
    CHECK(texts_of(table, 6) == Texts{"2", "4"});
    CHECK(table.detail(6, 1).text == "2 · 2 = 4");
    CHECK(problem_of(table, 7) == "x is not a column of this table");
    CHECK(problem_of(table, 8) == "y is not a column of this table");
    CHECK(texts_of(table, 9) == Texts{"8", "64"});
    CHECK(table.detail(4, 1).text == "y(2) = 8");
    CHECK(table.detail(5, 1).text == "y′(2) = 12");
    CHECK(sheet.names().variables == std::set<std::string, std::less<>>{"t"});
}

TEST_CASE("Table: formulas that cannot be calculated") {
    const Sheet sheet = sheet_with({"b = c"}, {{"x", {"1", "2"}},
                                               {"v", {"3", "4"}},
                                               {"k x"},
                                               {"p = q + 1"},
                                               {"q = p + 1"},
                                               {"r = r + 1"},
                                               {"(v^2)'"},
                                               {"x + Ans"},
                                               {"x/0"},
                                               {"b x"},
                                               {"2p"},
                                               {"∫(x, 0, 1)"}});
    const Table& table = sheet.tables()[0];
    CHECK(problem_of(table, 2) == "k is not defined");
    CHECK(table.columns()[2].missing == Texts{"k"});
    CHECK(problem_of(table, 3) == "p and q need each other, so none has a value");
    CHECK(problem_of(table, 4) == problem_of(table, 3));
    CHECK(problem_of(table, 5) == "r cannot be calculated from itself");
    CHECK(problem_of(table, 6) == "The derivative of v is not known, because v is a column");
    CHECK(problem_of(table, 7) == "Ans is only for lines, not for tables");
    CHECK(problem_of(table, 8) == "Division by zero");
    CHECK(problem_of(table, 9) == "b has no value yet");
    CHECK(problem_of(table, 10) == "There is a mistake in the column p");
    CHECK(problem_of(table, 11) == "An integral cannot be used in a column yet");
    for (std::size_t c = 2; c < table.columns().size(); ++c) {
        CHECK(table.cell(c, 0).kind == CellKind::Empty);
        CHECK_FALSE(table.columns()[c].plotted);
    }
}

TEST_CASE("Table: which columns become points") {
    const std::vector<std::string> numbers{"1", "2", "3"};
    // s against t^2: t itself is where the first column comes from.
    const Sheet sheet = sheet_with({}, {{"t^2"}, {"s", numbers}, {"t", numbers}, {"s/t"}});
    const Table& table = sheet.tables()[0];
    CHECK(texts_of(table, 0) == Texts{"1", "4", "9"});
    CHECK(table.columns()[1].plotted);
    CHECK_FALSE(table.columns()[2].plotted);
    CHECK(table.columns()[3].plotted);
}

TEST_CASE("Table: the curve whose values a column has") {
    const Sheet sheet = sheet_with({"f(x) = x^2", "f'(x)", "y = 2x", "y'", "a = 1", "a x + 1"},
                                   {{"x"},
                                    {"f(x)"},
                                    {"f'(x)"},
                                    {"f''(x)"},
                                    {"y(x)"},
                                    {"y'"},
                                    {"a x + 1"},
                                    {"a x + 2"},
                                    {"2f(x)"},
                                    {"f(2x)"},
                                    {"y"}},  // not the curve: what is typed in it
                                   TypedSteps{"0", "2", "1"});
    std::vector<int> curves;  // -1 for none
    for (const auto& column : sheet.tables()[0].columns()) {
        curves.push_back(column.curve ? static_cast<int>(*column.curve) : -1);
    }
    CHECK(curves == std::vector{-1, 0, 1, -1, 2, 3, 5, -1, -1, -1, -1});
}

TEST_CASE("Table: headings get names, and long tables end") {
    std::vector<std::string> many(10002, "1");
    many[3] = "2pi";
    const Sheet sheet = sheet_with({}, {{"", many}, {"", {"5"}}, {"Drop height (m)", {"", "6"}}});
    const Table& table = sheet.tables()[0];
    CHECK(table.rows() == 10000);
    CHECK(table.columns()[0].heading == "x");
    CHECK(table.columns()[1].heading == "y1");
    CHECK(table.columns()[2].heading == "y2 Drop height (m)");
    CHECK(table.columns()[2].note == "Drop height (m)");
    CHECK(table.values(1).size() == 10000);
    // Empty rows at the end do not count.
    const Sheet ended = sheet_with({}, {{"x", {"1", "2", "", " "}}, {"y", {"", "", "", ""}}});
    CHECK(ended.tables()[0].rows() == 2);
    CHECK(sheet_with({}, {}).tables()[0].rows() == 0);
}

TEST_CASE("Table: the headings for the values of a curve") {
    // Each line, and the columns that the button beside it makes. They give the same as the curve.
    const std::vector<Texts> examples = {
        {"f(x) = x^2 - 4", "x", "f(x)"}, {"g(t) = t^3", "t", "g(t)"},
        {"y = x^3 + 1", "x", "y(x)"},    {"y'", "x", "y'(x)"},
        {"f''(x)", "x", "f''(x)"},       {"x^2 + 1", "x", "x^2 + 1"},
        {"(x^3)'", "x", "(x^3)'"},       {"2x =", "x", "2x"},
        {"sin(x", "x", "sin(x)"},        {"a x", "x", "a x"},
    };
    Texts lines{"a = 3"};
    for (const Texts& example : examples) lines.push_back(example[0]);
    const Sheet curves(lines, AngleMode::Radians);
    CHECK(curves.table_headings(0).curve.empty());
    for (std::size_t i = 1; i < lines.size(); ++i) {
        INFO(lines[i]);
        const Sheet::TableHeadings headings = curves.table_headings(i);
        CHECK(headings.x == examples[i - 1][1]);
        CHECK(headings.curve == examples[i - 1][2]);
        const Sheet sheet =
            sheet_with(lines, {{headings.x}, {headings.curve}}, TypedSteps{"2", "3", "1/2"});
        CHECK(problem_of(sheet.tables()[0], 1).empty());
        CHECK(sheet.tables()[0].values(1)[1] == Catch::Approx(curves.value_at(i, 2.5)));
    }
}

TEST_CASE("Table: what to edit in a cell") {
    const Sheet sheet = sheet_with({"a = 2"}, {{"x"}, {"y", {" pi/6 ", "", "a+1"}}, {"x^2"}},
                                   TypedSteps{"0", "pi", "pi/3"});
    const Table& table = sheet.tables()[0];
    CHECK(table.input(0, 0) == "0");
    CHECK(table.input(0, 1) == "pi/3");
    CHECK(table.input(1, 0) == "pi/6");
    CHECK(table.input(1, 1).empty());
    CHECK(table.input(1, 2) == "a+1");
    CHECK(table.input(2, 1).empty());
    CHECK(table.input(0, 99).empty());
    const Sheet tenths = sheet_with({}, {{"x"}}, TypedSteps{"-0.5", "0", "0.25"});
    CHECK(tenths.tables()[0].input(0, 1) == "-0.25");
}

TEST_CASE("Table: the x of the next row") {
    const auto next = [](std::vector<std::string> x) {
        return sheet_with({"a = 2.5"}, {{"x", std::move(x)}}).tables()[0].next_text();
    };
    CHECK(next({"1", "2", "3"}) == "4");
    CHECK(next({"0", "0.1"}) == "0.2");
    CHECK(next({"0.1", "0.2"}) == "0.3");
    CHECK(next({"-0.6", "-0.3"}) == "0");
    CHECK(next({"pi/6", "pi/3"}) == "pi/2");
    CHECK(next({"0", "1/3"}) == "2/3");
    CHECK(next({"10", "8"}) == "6");
    CHECK(next({"2020", "2021", "2022"}) == "2023");
    CHECK(next({"a", "2a"}) == "7.5");
    CHECK(next({"1", "2", "4"}).empty());
    CHECK(next({"1", "1"}).empty());
    CHECK(next({"1", "abc"}).empty());
    CHECK(next({"1"}).empty());
    CHECK(sheet_with({}, {{"x"}}, TypedSteps{"0", "3", "1"}).tables()[0].next_text().empty());
}

TEST_CASE("Table: the C interface") {
    const char* const steps[] = {"0", "pi", "pi/2"};
    const CalcTypedColumn of_curve[] = {{"x", ""}, {"f(x)", ""}, {"1/x", ""}};
    const CalcTypedColumn measured[] = {
        {"t (s)", "0\n0.5\n"}, {"", "0.31\n1.22\nabc\nMars?"}, {"k t", ""}};
    CalcTable* const first = calc_table_create(of_curve, std::size(of_curve), steps);
    CalcTable* const second = calc_table_create(measured, std::size(measured), nullptr);
    const char* const lines[] = {"f(x) = sin(x)/2", "", ""};
    const CalcPlacedTable tables[] = {{1, first}, {2, second}};
    CalcSheet* const sheet =
        calc_sheet_create(lines, std::size(lines), false, tables, std::size(tables), nullptr);
    calc_table_destroy(first);  // the sheet keeps what it needs of them
    calc_table_destroy(second);

    const CalcTableResult curve = calc_sheet_table(sheet, 0);
    CHECK(curve.line == 1);
    CHECK(curve.rows == 3);
    REQUIRE(curve.column_count == 3);
    CHECK(curve.columns[0].kind == CalcColumnSteps);
    CHECK(curve.columns[1].kind == CalcColumnCalculated);
    CHECK(curve.columns[1].formula != nullptr);
    CHECK(std::string(curve.columns[1].name).empty());
    CHECK((curve.columns[1].has_curve && curve.columns[1].curve == 0));
    CHECK_FALSE((curve.columns[0].has_curve || curve.columns[2].has_curve));
    CHECK_FALSE((curve.columns[1].plotted || curve.columns[2].plotted));
    CHECK(calc_sheet_column_values(sheet, 0, 1)[1] == 0.5);
    const CalcCell half_pi = calc_sheet_cell(sheet, 0, 0, 1);
    CHECK(half_pi.kind == CalcCellNumber);
    CHECK(std::string(half_pi.text) == "π/2");
    CHECK(calc_sheet_cell(sheet, 0, 2, 0).kind == CalcCellNoValue);
    CHECK(calc_sheet_column_extent(sheet, 0, 1).before == 1);
    CHECK(calc_sheet_column_extent(sheet, 0, 1).behind == 2);
    CHECK(std::string(calc_sheet_cell_input(sheet, 0, 0, 1)) == "pi/2");
    CHECK(std::string(calc_sheet_table_headings(sheet, 0).x) == "x");
    CHECK(std::string(calc_sheet_table_headings(sheet, 0).curve) == "f(x)");
    CHECK(std::string(calc_sheet_table_headings(sheet, 1).curve).empty());
    const CalcCellDetail half = calc_sheet_cell_detail(sheet, 0, 1, 1);
    CHECK(half.formula != nullptr);
    CHECK(std::string(half.text) == "f(π/2) = 1/2 = 0.5");
    REQUIRE(half.copy_count == 2);
    CHECK(std::string(half.copies[0]) == "1/2");
    CHECK(std::string(half.copies[1]) == "0.5");
    const CalcCellDetail none = calc_sheet_cell_detail(sheet, 0, 2, 0);
    CHECK(none.formula == nullptr);
    CHECK(std::string(none.problem) == "Division by zero, because x is 0");

    const CalcTableResult typed = calc_sheet_table(sheet, 1);
    CHECK(typed.line == 2);
    CHECK(typed.rows == 4);
    REQUIRE(typed.column_count == 3);
    CHECK(std::string(typed.columns[0].name) == "t");
    CHECK(std::string(typed.columns[0].note) == "(s)");
    CHECK(std::string(typed.columns[1].heading) == "y");
    CHECK(typed.columns[1].plotted);
    CHECK(std::string(typed.columns[2].problem) == "k is not defined");
    REQUIRE(typed.columns[2].missing_count == 1);
    CHECK(std::string(typed.columns[2].missing[0]) == "k");
    CHECK(std::isnan(calc_sheet_column_values(sheet, 1, 1)[2]));
    CHECK(calc_sheet_cell(sheet, 1, 1, 2).kind == CalcCellWrong);
    CHECK(calc_sheet_cell(sheet, 1, 0, 3).kind == CalcCellEmpty);
    CHECK(std::string(calc_sheet_copied_cell(sheet, 1, 1, 1)) == "1.22");
    CHECK(std::string(calc_sheet_next_row(sheet, 0)).empty());

    const CalcNewHeading headings[] = {{"T", true, false},
                                       {"T", true, true},
                                       {"Drop height (m)", true, true},
                                       {"f(x)", false, true}};
    const char* const* const proper =
        calc_sheet_proper_headings(sheet, headings, std::size(headings));
    CHECK(std::string(proper[0]) == "T");
    CHECK(std::string(proper[1]) == "T2");
    CHECK(std::string(proper[2]) == "y Drop height (m)");
    CHECK(std::string(proper[3]) == "f(x)");
    calc_sheet_destroy(sheet);

    const CalcPasted* const pasted = calc_pasted_table("t (s)\tv (m/s)\n0\t0.31\n0.5\t1.22\n");
    REQUIRE(pasted != nullptr);
    REQUIRE(pasted->column_count == 2);
    CHECK(std::string(pasted->columns[1].heading) == "v (m/s)");
    CHECK(std::string(pasted->columns[1].cells) == "0.31\n1.22");
    CHECK(pasted->rows_left_out == 0);
    calc_pasted_destroy(pasted);
    CHECK(calc_pasted_table("x^2 + 1") == nullptr);
    const CalcPasted* const cells = calc_pasted_cells("1\t2\n\t4");
    REQUIRE(cells->column_count == 2);
    CHECK(std::string(cells->columns[0].cells) == "1\n");
    CHECK(std::string(cells->columns[1].cells) == "2\n4");
    calc_pasted_destroy(cells);
}

TEST_CASE("Table: a slider beside a long table is quick") {
    std::vector<std::string> x;
    std::vector<std::string> y;
    for (int k = 0; k < 10000; ++k) {
        x.push_back(std::format("{}", k * 0.1));
        y.push_back(std::format("{}", std::sin(k * 0.1)));
    }
    const auto typed =
        std::make_shared<const TypedTable>(std::vector<TypedColumn>{{"x", x}, {"y", y}, {"a y"}});
    double sum = 0;
    for (int k = 0; k < 20; ++k) {
        const Sheet sheet({std::format("a = {}", k), ""}, AngleMode::Radians, {{1, typed}});
        sum += sheet.tables()[0].values(2)[15];
    }
    CHECK(sum == Catch::Approx(190 * std::sin(1.5)));
}

// Two tables, the fits of their columns, and lines that use both: each name can be a column, the
// curve of a fit, a number, a list or a matrix, or have no value.
TEST_CASE("Table: whatever is in tables and beside them, each has what its kind promises") {
    const Texts headings{"x",
                         "t (s)",
                         "v (m/s)",
                         "T",
                         "r",
                         "y",
                         "a",
                         "L",
                         "i",
                         "",
                         "T - T(r)",
                         "v(t)",
                         "v - v(t)",
                         "v'(t)",
                         "T(r)",
                         "f(x)",
                         "f'(x)",
                         "y'",
                         "y - y(x)",
                         "f(t)",
                         "2x",
                         "p = 1/x",
                         "v^2",
                         "q z",
                         "(v - a t)^2",
                         "ln(v)",
                         "1/t",
                         "v - mean(v)",
                         "y - (a x + b)",
                         "P(X = x)",
                         "|w|",
                         "det(A)",
                         "A^T",
                         "v/",
                         "T''(r)",
                         "mean(L)",
                         "Ans",
                         "u = v(t) + b",
                         "(x^2)'",
                         "stats(v)",
                         "mt",
                         "p = k/v",
                         "1/v",
                         "T^2 (s^2)",
                         "a t^2",
                         "L - L(t)",
                         "y(x)",
                         "Time (s)"};
    const Texts cells{"0", "1", "2", "3", "5", "-2", "0.5", "1e6", "", "pi/6", "a", "1/0", "Mars"};
    const Texts texts{"v = m t + b",
                      "v = a t^2",
                      "v = m t",
                      "T = m r + b",
                      "T = a1 + b1 ln(r)",
                      "T = k r",
                      "y = m x + b",
                      "y ~ a e^(k x)",
                      "y = a f(x)",
                      "v = u + |w| t",
                      "v = a t + mean(L)",
                      "v = f(t)",
                      "f(x) = a x^2",
                      "f(x) = x^2 - 2",
                      "f(t) = 1",
                      "g(x) = f'(x) + a",
                      "a = 2",
                      "b = a + 1",
                      "k = 3",
                      "T = 5",
                      "m = n",
                      "v(3)",
                      "v'(2)",
                      "T(2)",
                      "T''(r)",
                      "y'",
                      "b",
                      "m",
                      "v^2",
                      "mean(v)",
                      "L = v",
                      "L = [1, 2]",
                      "stats(v)",
                      "histogram(v)",
                      "boxplot(T)",
                      "X ~ N(mean(v), 1)",
                      "X ~ B(3, 1/2)",
                      "P(X < a) = 0.95",
                      "P(X = a)",
                      "A = [v; t]",
                      "A = [1, 2; 3, 4]",
                      "A^-1 L",
                      "w = 3 + 4i",
                      "w = v(1) i",
                      "(a, v(a))",
                      "(t, v)",
                      "2x + y = 5",
                      "a x = b",
                      "v(t) = 3",
                      "x + v(2) = 1, a x = y",
                      "\u222b(v(t) dt, 0, 1)",
                      "x^2 = a",
                      "a^T",
                      "(v(x) - 1)'",
                      "1/v = a t + b",
                      "T^2 = k r",
                      "v t = k",
                      "L = a mt",
                      "mean(mt)",
                      "k = a + 1",
                      "v(r) = m r + b",
                      "y - x^2 = a"};
    const std::vector<Texts> pairs{
        {"t (s)", "v (m/s)"}, {"t", "v(t)"}, {"r", "T"}, {"x", "y"}, {"T", "v"}};
    std::mt19937_64 random(test_seed(20270108));
    const auto one_of = [&random](const Texts& from) { return from[random() % from.size()]; };
    std::size_t fits = 0;
    for (int round = 0; round < 1500; ++round) {
        Texts lines(3 + random() % 6);
        std::vector<PlacedTable> tables;
        std::string all;
        for (std::size_t i = 0; i < lines.size(); ++i) {
            if (i > 0 && (random() % 5 != 0 || tables.size() == 2)) {
                lines[i] = one_of(texts);
                all += lines[i] + "\n";
                continue;
            }
            std::vector<TypedColumn> columns(2 + random() % 4);
            const std::size_t rows = random() % 6;
            const Texts& usual = pairs[random() % pairs.size()];  // most often, numbers to fit
            const bool is_usual = random() % 4 != 0;
            for (std::size_t c = 0; c < columns.size(); ++c) {
                TypedColumn& column = columns[c];
                const bool has_numbers = is_usual && c < 2;
                column.heading = has_numbers ? usual[c] : one_of(headings);
                all += "| " + column.heading + " :";
                const bool typed = has_numbers || random() % 3 != 0;
                for (std::size_t row = 0; row < rows && typed; ++row) {
                    column.cells.push_back(random() % (has_numbers ? 15 : 3) == 0
                                               ? one_of(cells)
                                               : std::to_string(random() % 20));
                    all += " " + (column.cells.back().empty() ? "_" : column.cells.back());
                }
                all += " ";
            }
            all += "\n";
            tables.push_back({.line = i, .typed = std::make_shared<const TypedTable>(columns)});
        }
        INFO(all);
        std::optional<Sheet> made;
        CHECK_NOTHROW(made.emplace(lines, AngleMode::Radians, tables));
        if (!made) continue;
        REQUIRE(made->tables().size() == tables.size());
        for (std::size_t t = 0; t < tables.size(); ++t) {  // the headings as the App keeps them
            const TypedTable& typed = *tables[t].typed;
            std::vector<TypedColumn> columns(typed.columns().begin(), typed.columns().end());
            for (std::size_t c = 0; c < columns.size(); ++c) {
                columns[c].heading = made->tables()[t].columns()[c].heading;
            }
            tables[t].typed = std::make_shared<const TypedTable>(columns);
        }
        made.reset();
        CHECK_NOTHROW(made.emplace(lines, AngleMode::Radians, tables));
        if (!made) continue;
        const Sheet& sheet = *made;
        for (const Table& table : sheet.tables()) {
            for (std::size_t c = 0; c < table.columns().size(); ++c) {
                const std::string& problem = problem_of(table, c);
                for (std::size_t row = 0; row < table.rows(); ++row) {
                    const double value = table.values(c)[row];
                    CHECK((std::isnan(value) || (std::isfinite(value) && problem.empty())));
                    CHECK((table.cell(c, row).kind == CellKind::Number) == !std::isnan(value));
                    table.detail(c, row);
                    table.copied(c, row);
                }
            }
        }
        for (std::size_t i = 0; i < lines.size(); ++i) {
            const Line& line = sheet.lines()[i];
            INFO("line " << i);
            CHECK((line.kind != LineKind::Wrong || !line.problem.message.empty()));
            for (const double x : {-1.0, 0.0, 2.5}) {
                CHECK((!std::isfinite(sheet.value_at(i, x)) || line.has_curve()));
                sheet.slope_at(i, x);
            }
            if (!line.fit || line.fit->residuals.empty()) continue;
            // The button for the residuals adds this column.
            ++fits;
            std::vector<PlacedTable> more = tables;
            TypedTable typed = *more[line.fit->table].typed;
            INFO("residuals: " << line.fit->residuals);
            std::vector<TypedColumn> columns(typed.columns().begin(), typed.columns().end());
            columns.push_back({.heading = line.fit->residuals});
            more[line.fit->table].typed = std::make_shared<const TypedTable>(columns);
            const Sheet after(lines, AngleMode::Radians, more);
            const Table& table = after.tables()[line.fit->table];
            const std::string& problem = problem_of(table, columns.size() - 1);
            INFO(problem);
            // (x^2)' above the first column cannot be read if another one is called x. And an L of
            // this table hides the one with numbers that the fit has used.
            CHECK((problem.empty() || !problem_of(table, 0).empty() ||
                   problem.starts_with("The derivative of x is not known") ||
                   problem == "L has no numbers"));
        }
    }
    CHECK(fits > 200);
}
