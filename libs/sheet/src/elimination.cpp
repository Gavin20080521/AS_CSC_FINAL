#include "elimination.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <optional>
#include <span>
#include <utility>
#include <vector>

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

// Each step adds up the errors of its numbers.
Reduced eliminated(Grid grid, std::size_t columns) {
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

// The same with smaller errors, if the 1s of all rows are in the first columns. eliminated() takes
// each number to be as wrong as it can be, in the worst direction: for √2 and the like, that is a
// thousand times too much after eight rows.
//
// This takes the numbers of the grid to be right: B x = a, where B is its first columns and a is
// another one. The right numbers are B + D and a + d, and give x + e. So (B + D) e = d - D x, and
//     |e| <= |(B + D)^-1| (|d| + |D| |x|).
// With the inverse X of B, and m < 1 for the largest sum of a row of |X| |D|, no number of
// (B + D)^-1 is larger than that of |X| plus m/(1 - m) times the largest in its column.
std::optional<Reduced> with_smaller_errors(const Grid& grid, std::size_t columns) {
    const std::size_t size = grid.rows;
    if (columns < size) return std::nullopt;
    Grid with_inverse(size, grid.columns + size);
    for (std::size_t row = 0; row < size; ++row) {
        for (std::size_t c = 0; c < grid.columns; ++c) {
            with_inverse.at(row, c) = grid.at(row, c).with_error(0);
        }
        with_inverse.at(row, grid.columns + row) = Quantity(1);
    }
    Reduced found = eliminated(std::move(with_inverse), size);
    if (found.pivots.size() < size) return std::nullopt;

    const auto size_at = [&found](std::size_t row, std::size_t column) {
        const Quantity& number = found.grid.at(row, column);
        return std::fabs(number.value()) + number.error();
    };
    double most = 0;                    // m
    std::vector<double> largest(size);  // in each column of |X|
    for (std::size_t row = 0; row < size; ++row) {
        double sum = 0;
        for (std::size_t k = 0; k < size; ++k) {
            const double x = size_at(row, grid.columns + k);
            largest[k] = std::max(largest[k], x);
            for (std::size_t c = 0; c < size; ++c) sum += x * grid.at(k, c).error();
        }
        most = std::max(most, sum);
    }
    constexpr double kMost = 0.01;
    if (!(most < kMost)) return std::nullopt;  // also if it is no number
    constexpr double kRounding = 1 + 1e-9;     // of the sums here

    Reduced result{.grid = Grid(size, grid.columns), .pivots = std::move(found.pivots)};
    for (std::size_t c = 0; c < grid.columns; ++c) {
        std::vector<double> wrong(size);  // |d| + |D| |x|
        double everywhere = 0;
        for (std::size_t k = 0; k < size && c >= size; ++k) {
            wrong[k] = grid.at(k, c).error();
            for (std::size_t j = 0; j < size; ++j) {
                wrong[k] += grid.at(k, j).error() * size_at(j, c);
            }
            everywhere += most / (1 - most) * largest[k] * wrong[k];
        }
        for (std::size_t row = 0; row < size; ++row) {
            const Quantity& number = found.grid.at(row, c);
            double error = number.error() + everywhere;
            for (std::size_t k = 0; k < size; ++k) {
                error += size_at(row, grid.columns + k) * wrong[k];
            }
            result.grid.at(row, c) = number.with_error(error * kRounding);
        }
    }
    // The determinant of B + D is that of B times that of 1 + X D, which is a product of `size`
    // numbers that are at most m away from 1.
    const Quantity& determinant = found.determinant;
    const double part = std::expm1(static_cast<double>(size) * std::log1p(most));
    result.determinant = determinant.with_error(
        (determinant.error() + part * std::fabs(determinant.value())) * kRounding);
    return result;
}

}  // namespace

Reduced reduced(Grid grid, std::size_t columns) {
    Reduced result = eliminated(grid, columns);
    if (!result.is_certain || !are_accurate(result.grid.numbers) ||
        !are_accurate(std::span(&result.determinant, 1))) {
        if (auto better = with_smaller_errors(grid, columns)) return std::move(*better);
    }
    return result;
}

}  // namespace calc::sheet
