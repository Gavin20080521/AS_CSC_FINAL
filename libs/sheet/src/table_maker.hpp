#pragma once

// Only for the files of this library.

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "calc/sheet/table.hpp"

namespace calc::sheet {

// Makes a table while its sheet is calculated (sheet.cpp). Nobody can change it afterwards.
class TableMaker {
  public:
    using Source = Table::Source;

    TableMaker(const PlacedTable& placed, expr::AngleMode angle_mode);

    const Table& table() const { return table_; }
    Table take() { return std::move(table_); }
    const TypedTable& typed() const { return *table_.typed_; }

    std::vector<Column>& columns() { return table_.columns_; }
    // The columns by their names. All of them are known before the first one is calculated.
    ColumnPlaces& places() { return table_.places_; }
    const ColumnPlaces& places() const { return table_.places_; }
    Source& source(std::size_t column) { return table_.sources_[column]; }

    // The values of the steps, which say how many rows there are if the other columns have fewer.
    void set_steps(std::vector<double> values);
    // Says which columns the graph shows as points, once it is known what each one uses.
    void find_plotted();

  private:
    Table table_;
};

// What is in a cell without the spaces around it, also those that do not break.
std::string_view trimmed_cell(std::string_view cell);
// The value of a number that is typed as only its digits: 2.5, −2.5 or 1.5e-3, but not 1/2.
std::optional<double> plain_number(std::string_view cell);
// Whether something in a cell says that there is no number: "n/a", "-", "?".
bool is_missing_mark(std::string_view cell);
// 2024-01-05, 5.1.2024 or 12:30, which would be sums and quotients as mathematics.
bool is_date_or_time(std::string_view cell);

// A formula as a text on one row: "π/6", "√2", "(a + 1)/2", "x²".
std::string text_on_one_row(const Formula& formula);

}  // namespace calc::sheet
