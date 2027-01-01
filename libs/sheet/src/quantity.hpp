#pragma once

// The numbers that systems of equations and matrices are calculated with (step 23). Only for the
// code of calc_sheet.

#include <cstdint>
#include <optional>
#include <span>

#include "calc/expr/wide.hpp"
#include "calc/sheet/exact.hpp"

namespace calc::sheet {

// A whole number of 128 bits. Such a type is no part of the C++ standard, but both compilers have
// it.
__extension__ typedef __int128 LongWhole;

// A real number. It is an exact fraction as long as that fits into 128 bits: so there is a 1/3 in
// the inverse of a matrix, and a determinant that should be 0 is 0. Where that does not fit, and
// for numbers such as √2, it has up to 30 digits, and knows how far it can be from the right number
// because of rounding. If it can be 0, it is taken to be 0.
class Quantity {
  public:
    Quantity() = default;  // 0
    explicit Quantity(std::int64_t whole) : Quantity(Fraction{whole, 1}) {}

    // above/below, for a `below` that is not 0
    static Quantity fraction(std::int64_t above, std::int64_t below);
    // A number that was calculated as a double, or typed as one. If it is a decimal such as 3.14,
    // or a fraction of small numbers such as 1/3, but for rounding, it is taken to be that.
    static Quantity of(double value);

    double value() const { return value_.high; }
    // How far the value can be from the right number, never more than this. 0 for a fraction.
    double error() const { return error_; }
    // The same value with another error. A fraction stays as it is.
    Quantity with_error(double error) const { return exact_ ? *this : Quantity(value_, error); }
    bool is_exact() const { return exact_.has_value(); }
    bool is_zero() const;
    bool is_one() const;

    // The fraction, if its numbers are short enough to show it: 1/3, or 5 for a whole number.
    std::optional<ExactNumber> shown_fraction() const;

    Quantity operator-() const;
    friend Quantity operator+(const Quantity& a, const Quantity& b);
    friend Quantity operator-(const Quantity& a, const Quantity& b);
    friend Quantity operator*(const Quantity& a, const Quantity& b);
    // For a b that is not 0
    friend Quantity operator/(const Quantity& a, const Quantity& b);

  private:
    struct Fraction {  // in lowest terms, with `below` from 1 on
        LongWhole above = 0;
        LongWhole below = 1;
    };
    explicit Quantity(const Fraction& exact);
    Quantity(expr::Wide value, double error) : exact_(std::nullopt), value_(value), error_(error) {}

    // These give nothing if the numbers of the fraction would be too long.
    static std::optional<Fraction> reduced(LongWhole above, LongWhole below);
    static std::optional<Fraction> sum(const Fraction& a, const Fraction& b);
    static std::optional<Fraction> product(const Fraction& a, const Fraction& b);

    std::optional<Fraction> exact_ = Fraction{};
    expr::Wide value_{};
    double error_ = 0;
};

// a^n
Quantity power(Quantity a, std::uint64_t n);

// Whether the 10 digits that a result shows are right for each of the numbers. One that is taken to
// be 0 has to be so small that it would change none of the 10 digits of the largest.
bool are_accurate(std::span<const Quantity> numbers);

}  // namespace calc::sheet
