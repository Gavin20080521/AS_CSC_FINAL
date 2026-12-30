#pragma once

#include <cstddef>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "calc/expr/trig.hpp"
#include "calc/sheet/evaluator.hpp"
#include "calc/sheet/expression.hpp"
#include "calc/sheet/formula.hpp"
#include "calc/sheet/problem.hpp"
#include "calc/sheet/statistics.hpp"

namespace calc::sheet {

// Tables between the lines of a sheet (docs/07-mac-app.md, section 3, step 22).

inline constexpr std::size_t kMaxTableRows = 10000;
inline constexpr std::size_t kMaxTableColumns = 100;

// A column as it is typed: its heading (heading.hpp), and its cells from the top. A column that its
// heading says how to calculate has no cells.
struct TypedColumn {
    std::string heading{};
    std::vector<std::string> cells{};
};

// "x from 0 to 2pi step pi/6", which is the first column of the table of a curve.
struct TypedSteps {
    std::string from{};
    std::string to{};
    std::string step{};
};

// A table as it is typed. It never changes, and it knows its plain numbers already, so all the
// sheets that are made while something else is typed can share it.
class TypedTable {
  public:
    // Columns and rows after the most that a table can have are left out.
    explicit TypedTable(std::vector<TypedColumn> columns, std::optional<TypedSteps> steps = {});

    const std::vector<TypedColumn>& columns() const { return columns_; }
    // If the table has steps, they are its first column, whose cells do not count.
    const std::optional<TypedSteps>& steps() const { return steps_; }
    // The rows down to the last one with something in it.
    std::size_t rows() const { return rows_; }
    // For each row of a column, the number that is typed there, or NaN.
    const std::vector<double>& numbers(std::size_t column) const { return numbers_[column]; }
    // The rows with something else, such as 2pi, a + 1 or a word.
    const std::vector<std::size_t>& others(std::size_t column) const { return others_[column]; }
    bool has_cells(std::size_t column) const { return has_cells_[column]; }
    // What is in a cell, without spaces around it.
    std::string_view cell(std::size_t column, std::size_t row) const;

  private:
    std::vector<TypedColumn> columns_;
    std::optional<TypedSteps> steps_;
    std::size_t rows_ = 0;
    std::vector<std::vector<double>> numbers_;
    std::vector<std::vector<std::size_t>> others_;
    std::vector<bool> has_cells_;
};

// A table and its place: the line, which has no text, that it stands for.
struct PlacedTable {
    std::size_t line = 0;
    std::shared_ptr<const TypedTable> typed{};
};

enum class ColumnKind {
    Typed,
    Steps,       // from … to … step …
    Calculated,  // f(x), or p = 1/u
    Words        // typed, but nothing in it is a number: the names of the planets
};

struct Column {
    ColumnKind kind = ColumnKind::Typed;
    std::string heading{};  // as it should be kept: with a name, if it had none (proper_headings())
    std::string name{};     // what formulas call it, or "" for f(x)
    Formula formula{};      // the name and the formula at its top
    std::string note{};     // beside it in gray: "(m/s)"
    // Why a calculated column has no values, or what is wrong with the steps.
    Problem problem{};
    std::vector<std::string> missing{};  // as for a line: names that a line such as a = 1 can give
    // Whether the graph shows its values as points: not those of a curve such as f(x), which is
    // there already, nor others that come only from the first column.
    bool plotted = false;
    // f(x): the line of the sheet whose curve has these values.
    std::optional<std::size_t> curve{};
};

enum class CellKind {
    Empty,
    Number,
    NoValue,  // the formula of the column has no value in this row, as 1/x for 0
    Wrong,    // what is typed is no number
    Word      // text that says itself that it is no number: Mars, n/a
};

struct Cell {
    CellKind kind = CellKind::Empty;
    double value = std::numeric_limits<double>::quiet_NaN();
    std::string text{};  // "0.8660254", "−2", "π/6", "—"
    // How many characters of the text are behind the place where the decimal points of a column
    // are one below the other: 8 of "0.8660254", with its point, 9 of "9.537×10⁻⁷", none of "−2".
    std::size_t behind = 0;
};

// How much room the numbers of a column need: the most characters before the place where their
// decimal points are one below the other, and behind it. 2 and 8 for −2 and 0.8660254.
struct Extent {
    std::size_t before = 0;
    std::size_t behind = 0;
};

// What is shown below a table for the cell that is chosen: "f(π/3) = √3/2 ≈ 0.8660254038", or why
// it has no value. Nothing for a number that is typed, which says all of it already.
struct CellDetail {
    std::optional<Formula> formula{};
    std::string text{};                 // the same as plain text
    std::vector<std::string> copies{};  // the result as a copy gives it: "√3/2", "0.8660254038"
    Problem problem{};
};

// The values of a table in one sheet. Those of a calculated column are worked out when they are
// first needed.
class Table {
  public:
    std::size_t line() const { return line_; }
    const std::vector<Column>& columns() const { return columns_; }
    std::size_t rows() const { return rows_; }

    // One value for each row; NaN where there is none.
    std::span<const double> values(std::size_t column) const;
    Cell cell(std::size_t column, std::size_t row) const;
    Extent extent(std::size_t column) const;
    CellDetail detail(std::size_t column, std::size_t row) const;
    // What to edit in a cell: what was typed, "pi/6", or what gives the x of a step again. "" for
    // a calculated column.
    std::string input(std::size_t column, std::size_t row) const;
    // A cell as a copy gives it to a spreadsheet: "0.8660254038", or a word. "" if it is empty.
    std::string copied(std::size_t column, std::size_t row) const;
    // What to type into the first column of the next row if it goes on as the last rows do: "4"
    // after 1, 2 and 3, "pi/2" after pi/6 and pi/3. "" if their steps are not the same.
    std::string next_text() const;
    // Of the numbers in a block of cells: how many there are, their sum and their mean. Empty if
    // there are none.
    std::vector<Statistic> summary(std::size_t from_column, std::size_t to_column,
                                   std::size_t from_row, std::size_t to_row) const;

  private:
    friend class TableMaker;

    // Where the values of a column come from.
    struct Source {
        // Of a typed one, the cells that are not plain numbers, by row.
        std::map<std::size_t, ExpressionPtr> expressions{};
        std::map<std::size_t, Problem> problems{};
        std::set<std::size_t> words{};
        std::set<std::size_t> decimals{};  // a + 1, where a is 2.5; see `decimal`
        // Of a calculated one: its formula as it is shown, the same ready to calculate, and the
        // columns that it uses.
        ExpressionPtr expression{};
        Prepared prepared{};
        std::vector<std::size_t> uses{};
        bool decimal = false;  // the results are only decimals, as those of 0.5x (step 20)
        // What there is besides the plain numbers of a typed one.
        std::optional<std::vector<double>> values{};
        // How the numbers of a calculated one are written: the most digits behind the point.
        std::optional<int> places{};
        std::optional<Extent> extent{};
    };

    CellKind kind_of(std::size_t column, std::size_t row) const;
    std::vector<double> row_of(const Source& source, std::size_t row) const;
    bool is_decimal(std::size_t column, std::size_t row) const;
    int places(std::size_t column) const;
    // What a formula has in the place of the name of a column, for the numbers of one row.
    ExpressionPtr cell_expression(std::size_t column, std::size_t row) const;
    ExpressionPtr with_cells(const ExpressionPtr& e, std::size_t row) const;
    std::string name_of(std::size_t column) const;

    std::size_t line_ = 0;
    expr::AngleMode angle_mode_ = expr::AngleMode::Radians;
    std::shared_ptr<const TypedTable> typed_{};
    std::size_t rows_ = 0;
    std::vector<Column> columns_{};
    ColumnPlaces places_{};
    mutable std::vector<Source> sources_{};
};

// A number for a cell of a calculated column, with at most `places` digits behind the point:
// "0.8660254", "−2". Scientific if that would leave only one digit of it, "1.234×10⁻⁵", or if it
// is large.
std::string table_number(double value, int places);

}  // namespace calc::sheet
