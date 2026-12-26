#pragma once

// Only for the files of this library.

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "calc/sheet/expression.hpp"
#include "calc/sheet/reader.hpp"

namespace calc::sheet {

// What the formulas of lines and of columns can call the columns of a table (docs/07-mac-app.md,
// section 3, step 22).
struct TableNames {
    std::size_t line = 0;  // the line that the table stands for
    struct Column {
        std::string name{};     // nameless_column() if there is only a formula at its top
        std::string formula{};  // "v^2", or "" for a column of typed numbers called v
        bool typed = false;     // its numbers are typed, and the formula only says what they are
    };
    std::vector<Column> columns{};

    std::string_view axis() const { return columns.empty() ? std::string_view() : columns[0].name; }
    std::optional<std::size_t> find(std::string_view name) const;  // the column of that name
    std::string title(std::size_t column) const;  // for a sentence: "v", "θ1" or "v²"
};

// A column without a name, as a table that was pasted has one with "t^2 (s²)" at its top. Inside,
// it is a variable with the name nameless_column() (names.hpp).
struct NamelessColumn {
    std::size_t column = 0;
    std::string name{};
    ExpressionPtr formula{};  // t^2
    // Whether t^2 in a formula means this column: if t is no column itself, or for the first
    // column, over which the graph shows the others.
    bool in_formulas = false;
};
// Those of a table. Their formulas are read with `names`.
std::vector<NamelessColumn> nameless_columns(const TableNames& table, const Names& names);

// The expression with the columns in the place of their formulas, and the other way round, as it
// was typed.
ExpressionPtr with_columns(const ExpressionPtr& e, const std::vector<NamelessColumn>& columns);
ExpressionPtr with_formulas(const ExpressionPtr& e, const std::vector<NamelessColumn>& columns);
// The column that has exactly this formula at its top, or null.
const NamelessColumn* column_with_formula(const Expression& e,
                                          const std::vector<NamelessColumn>& columns);
// Column `column` in the place of `e`.
ExpressionPtr column_at(const Expression& e, const NamelessColumn& column);

}  // namespace calc::sheet
