#pragma once

// Fractions for the tests of systems of equations and of matrices, which have to find out on their
// own what is right.

#include <cstddef>
#include <cstdint>
#include <format>
#include <numeric>
#include <string>
#include <vector>

// a/b in lowest terms, as the tests calculate with it themselves
struct Ratio {
    std::int64_t above = 0;
    std::int64_t below = 1;

    Ratio(std::int64_t a, std::int64_t b = 1) : above(a), below(b) {
        const std::int64_t divisor = std::gcd(a, b) * (b < 0 ? -1 : 1);
        above /= divisor;
        below /= divisor;
    }
    Ratio operator+(const Ratio& other) const {
        return {above * other.below + other.above * below, below * other.below};
    }
    Ratio operator*(const Ratio& other) const { return {above * other.above, below * other.below}; }
    std::string text() const {
        return below == 1 ? std::to_string(above) : std::format("{}/{}", above, below);
    }
};

// The determinant of whole numbers, by its definition: no division, so nothing is rounded.
inline std::int64_t determinant(const std::vector<std::vector<std::int64_t>>& rows) {
    if (rows.empty()) return 1;
    std::int64_t sum = 0;
    for (std::size_t k = 0; k < rows.size(); ++k) {
        std::vector<std::vector<std::int64_t>> rest(rows.begin() + 1, rows.end());
        for (auto& row : rest) row.erase(row.begin() + static_cast<std::ptrdiff_t>(k));
        sum += (k % 2 == 0 ? 1 : -1) * rows[0][k] * determinant(rest);
    }
    return sum;
}
