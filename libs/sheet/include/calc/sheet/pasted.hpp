#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "calc/sheet/table.hpp"

namespace calc::sheet {

// What was copied from a spreadsheet, a web page or a file (docs/07-mac-app.md, section 3, step
// 22), as cells: row by row, all rows with the same number of cells. Between the cells of a row are
// tabs, semicolons, commas, | or spaces. 1,234.5 becomes 1234.5, and 1,5 becomes 1.5: all the cells
// together show which of the two a comma is. Never empty.
std::vector<std::vector<std::string>> read_pasted_cells(std::string_view text);

// The same as the columns of a new table, if it is one: at least two rows and two columns, most of
// them numbers, or one column of at least three numbers and nothing else. Words in the first row
// are the headings, also with a row of units below them. If the names are in the first column, or
// if there are only two long rows of numbers, the rows become the columns.
struct PastedTable {
    std::vector<TypedColumn> columns{};
    std::size_t rows_left_out = 0;  // after the most rows that a table can have
};
std::optional<PastedTable> read_pasted_table(std::string_view text);

}  // namespace calc::sheet
