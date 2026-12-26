#pragma once

// Only for the files of this library.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <type_traits>
#include <utility>
#include <vector>

#include "wide_functions.hpp"

namespace calc::stats {

template <class Real>
Real dot_product(const std::vector<Real>& a, const std::vector<Real>& b) {
    Real sum{};
    for (std::size_t k = 0; k < a.size(); ++k) sum = sum + a[k] * b[k];
    return sum;
}

template <class Real>
void subtract(std::vector<Real>& from, Real times, const std::vector<Real>& column) {
    for (std::size_t k = 0; k < from.size(); ++k) from[k] = from[k] - times * column[k];
}

// The length of a column, also if the squares of its numbers are too large or too small for a
// double. Infinite if one of them is no number.
template <class Real>
Real length_of(const std::vector<Real>& column) {
    double largest = 0;
    for (const Real& a : column) {
        if (!std::isfinite(high_of(a))) return Real{INFINITY};
        largest = std::max(largest, std::fabs(high_of(a)));
    }
    if (largest == 0) return Real{};
    const Real unit{std::ldexp(1.0, std::ilogb(largest))};
    Real sum{};
    for (const Real& a : column) sum = sum + (a / unit) * (a / unit);
    return unit * Functions<Real>::square_root(sum);
}

// Columns, and what they are made of: others that are at right angles to each other and have the
// length 1. This is the QR decomposition with the modified Gram-Schmidt method, where each step is
// done twice, so that no digits get lost. The normal equations would lose twice as many
// (docs/01-requirements.md).
template <class Real>
class Orthogonal {
  public:
    using Column = std::vector<Real>;

    // Less of a column than this is nothing but rounding: the columns before it make it up.
    static constexpr double kNothing = std::is_same_v<Real, double> ? 1e-13 : 1e-25;

    // Its numbers must be finite.
    void add(Column column) {
        const Real length = length_of(column);
        const std::size_t j = columns_.size();
        std::vector<Real> parts(j + 1, Real{});
        double rest = 0;
        if (high_of(length) > 0) {
            for (Real& a : column) a = a / length;
            parts = take_out(column);
            const Real left = length_of(column);
            rest = high_of(left);
            if (rest < kNothing) rest = 0;
            for (Real& a : column) a = rest > 0 ? a / left : Real{};
            parts.push_back(rest > 0 ? left : Real{});
        }
        columns_.push_back(std::move(column));
        parts_.push_back(std::move(parts));
        lengths_.push_back(length);
        rests_.push_back(rest);
    }

    std::size_t size() const { return columns_.size(); }
    // How much of column j, as a part of its length, the columns before it do not make up.
    double rest(std::size_t j) const { return rests_[j]; }
    const Real& length(std::size_t j) const { return lengths_[j]; }

    // Takes everything out of `column` that the columns can make. Returns how much that is of each
    // of those at right angles.
    std::vector<Real> take_out(Column& column) const {
        std::vector<Real> found(size(), Real{});
        for (int twice = 0; twice < 2; ++twice) {
            for (std::size_t j = 0; j < size(); ++j) {
                if (rests_[j] == 0) continue;
                const Real times = dot_product(columns_[j], column);
                found[j] = found[j] + times;
                subtract(column, times, columns_[j]);
            }
        }
        return found;
    }

    // How much of each column gives the same as `parts` of those at right angles. None of one that
    // the others make up.
    std::vector<Real> combine(const std::vector<Real>& parts) const {
        std::vector<Real> times(size(), Real{});
        for (std::size_t j = size(); j-- > 0;) {
            if (rests_[j] == 0) continue;
            Real sum = j < parts.size() ? parts[j] : Real{};
            for (std::size_t k = j + 1; k < size(); ++k) sum = sum - parts_[k][j] * times[k];
            times[j] = sum / parts_[j][j];
        }
        for (std::size_t j = 0; j < size(); ++j) {
            if (rests_[j] > 0) times[j] = times[j] / lengths_[j];
        }
        return times;
    }

    // How much of each column before it makes up column j, whose rest() is 0, relative to their
    // lengths.
    std::vector<double> makeup(std::size_t j) const {
        std::vector<Real> parts = parts_[j];
        parts.resize(j);
        const std::vector<Real> times = combine(parts);
        std::vector<double> shares(size(), 0);
        for (std::size_t k = 0; k < j; ++k) shares[k] = high_of(times[k] * lengths_[k]);
        return shares;
    }

    // For each column, how much the number that belongs to it can change if one with the length 1
    // is added to what the columns have to make.
    std::vector<double> influences() const {
        std::vector<double> squares(size(), 0);
        for (std::size_t k = 0; k < size(); ++k) {
            std::vector<Real> unit(size(), Real{});
            unit[k] = Real{1};
            const std::vector<Real> times = combine(unit);
            for (std::size_t j = 0; j < size(); ++j) {
                squares[j] = std::hypot(squares[j], high_of(times[j]));
            }
        }
        return squares;
    }

    // The part of column j that column k ≤ j of those at right angles has, for the length 1.
    double part(std::size_t j, std::size_t k) const { return high_of(parts_[j][k]); }

  private:
    std::vector<Column> columns_;           // at right angles
    std::vector<std::vector<Real>> parts_;  // how much of each of them each column has
    std::vector<Real> lengths_;
    std::vector<double> rests_;
};

}  // namespace calc::stats
