#pragma once

// Numbers in rows and columns, and how the numbers below and above others become 0: that solves the
// equations of a system, and gives the inverse, the determinant and the reduced row echelon form of
// a matrix (step 23). Only for the code of calc_sheet.

#include <cstddef>
#include <vector>

#include "quantity.hpp"

namespace calc::sheet {

struct Grid {
    std::size_t rows = 0;
    std::size_t columns = 0;
    std::vector<Quantity> numbers{};  // one row after the other

    Grid() = default;
    Grid(std::size_t row_count, std::size_t column_count)
        : rows(row_count), columns(column_count), numbers(row_count * column_count) {}

    Quantity& at(std::size_t row, std::size_t column) { return numbers[row * columns + column]; }
    const Quantity& at(std::size_t row, std::size_t column) const {
        return numbers[row * columns + column];
    }
};

struct Reduced {
    // In reduced row echelon form: each row begins with a 1, further to the right than that of the
    // row above, with only zeros above and below it. Rows of zeros are at the end.
    Grid grid{};
    std::vector<std::size_t> pivots{};  // the column of the 1 of each row that has one
    // Of the first columns, if there are as many as rows
    Quantity determinant{};
    // Whether each number that was taken to be 0 is so small beside the others that it must be.
    // Without that, nobody knows how many rows of zeros there are.
    bool is_certain = true;
};

// Looks for the 1 of each row only in the first `columns` columns. Those behind them are what is
// after the = of equations, or what becomes the inverse; where the rest of a row is 0, they are
// what is left of them.
Reduced reduced(Grid grid, std::size_t columns);

}  // namespace calc::sheet
