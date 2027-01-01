#include "elimination.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <optional>
#include <utility>

namespace calc::sheet {
namespace {

// The row, from `first` on, whose number in the column is the best one to divide by: the largest
// one beside the others in its row, so that rounding matters least. Nothing if all are 0.
std::optional<std::size_t> best_row(const Grid& grid, std::size_t first, std::size_t column) {
    std::optional<std::size_t> best;
    double best_size = 0;
    for (std::size_t row = first; row < grid.rows; ++row) {
        if (grid.at(row, column).is_zero()) continue;
        double largest = 0;
        for (std::size_t c = column; c < grid.columns; ++c) {
            largest = std::max(largest, std::fabs(grid.at(row, c).value()));
        }
        const double size = std::fabs(grid.at(row, column).value()) / largest;
        if (!best || size > best_size) {
            best = row;
            best_size = size;
        }
    }
    return best;
}

double largest_of(const Grid& grid) {
    double largest = 0;
    for (const Quantity& number : grid.numbers) {
        largest = std::max(largest, std::fabs(number.value()));
    }
    return largest;
}

}  // namespace

Reduced reduced(Grid grid, std::size_t columns) {
    constexpr double kNothing = 1e-9;
    const double limit = kNothing * largest_of(grid);
    Reduced result{.determinant = Quantity(1)};
    // Puts a real 0 in the place of a number that can be 0.
    const auto clear = [&](Quantity& number) {
        if (!number.is_zero()) return;
        result.is_certain = result.is_certain && number.error() <= limit;
        number = Quantity();
    };
    for (std::size_t column = 0; column < columns; ++column) {
        const std::size_t row = result.pivots.size();
        const auto best = row < grid.rows ? best_row(grid, row, column) : std::nullopt;
        if (!best) {
            result.determinant = Quantity();
            for (std::size_t r = row; r < grid.rows; ++r) clear(grid.at(r, column));
            continue;
        }
        if (*best != row) {
            for (std::size_t c = 0; c < grid.columns; ++c) {
                std::swap(grid.at(*best, c), grid.at(row, c));
            }
            result.determinant = -result.determinant;
        }
        const Quantity pivot = std::exchange(grid.at(row, column), Quantity(1));
        result.determinant = result.determinant * pivot;
        for (std::size_t c = column + 1; c < grid.columns; ++c) {
            grid.at(row, c) = grid.at(row, c) / pivot;
        }
        for (std::size_t other = 0; other < grid.rows; ++other) {
            if (other == row) continue;
            const Quantity factor = std::exchange(grid.at(other, column), Quantity());
            if (factor.is_exact() && factor.is_zero()) continue;
            for (std::size_t c = column + 1; c < grid.columns; ++c) {
                const Quantity& above = grid.at(row, c);
                if (above.is_exact() && above.is_zero()) continue;
                grid.at(other, c) = grid.at(other, c) - factor * above;
            }
        }
        result.pivots.push_back(column);
    }
    for (std::size_t row = result.pivots.size(); row < grid.rows; ++row) {
        for (std::size_t c = columns; c < grid.columns; ++c) clear(grid.at(row, c));
    }
    result.grid = std::move(grid);
    return result;
}

}  // namespace calc::sheet
