#pragma once

// Arithmetic with complex numbers, which complex_evaluator.cpp and equation.cpp calculate with.
// Only for the code of calc_sheet.

#include <optional>

#include "calc/expr/trig.hpp"
#include "calc/sheet/complex.hpp"

namespace calc::sheet {

// A complex number, and how far each of its two parts can be from the right one because of
// rounding. A part that is not larger than that is 0: (-1 + √3 i)^3 is 8, and not 8 - 10^-15 i. But
// 10^15 + i keeps its i, because nothing is rounded there. So whether a number is real, and on
// which side of the negative numbers it is, does not depend on rounding.
struct RoundedComplex {
    Complex value{};
    Complex error{};

    bool is_real() const { return value.is_real(); }
    bool is_zero() const { return value == Complex{}; }
};

// A number that was typed, or the value of a name. Whole numbers are taken to be exact.
RoundedComplex rounded(const Complex& value);
inline RoundedComplex rounded(double value) { return rounded(Complex{value, 0}); }

RoundedComplex operator+(const RoundedComplex& a, const RoundedComplex& b);
RoundedComplex operator-(const RoundedComplex& a, const RoundedComplex& b);
RoundedComplex operator-(const RoundedComplex& a);
RoundedComplex operator*(const RoundedComplex& a, const RoundedComplex& b);
// For a b that is not 0
RoundedComplex operator/(const RoundedComplex& a, const RoundedComplex& b);

// Of all roots, the one that is nearest to the positive numbers, and of two such the one above
// them: √-4 is 2i. For a whole number n from 1 on.
RoundedComplex square_root(const RoundedComplex& z);
RoundedComplex root(const RoundedComplex& z, double n);
// z^n for a whole number n from -kMostWholePower to kMostWholePower. Not for 0 to a negative power.
inline constexpr double kMostWholePower = 1e9;
RoundedComplex whole_power(const RoundedComplex& z, double n);
// e^z, with the angle in radians: e^(a + bi) = e^a (cos(b) + i sin(b))
RoundedComplex exponential(const RoundedComplex& z);
// ln|z| + i arg(z), for a z that is not 0
RoundedComplex logarithm(const RoundedComplex& z);

RoundedComplex modulus(const RoundedComplex& z);  // |z|
// The angle of z, from more than -π up to π, or in degrees; for a z that is not 0
RoundedComplex argument(const RoundedComplex& z, expr::AngleMode mode);
RoundedComplex conjugate(const RoundedComplex& z);

RoundedComplex sine(const RoundedComplex& z, expr::AngleMode mode);
RoundedComplex cosine(const RoundedComplex& z, expr::AngleMode mode);
// Not where the cosine is 0, and not for i and -i
RoundedComplex tangent(const RoundedComplex& z, expr::AngleMode mode);
RoundedComplex arcsine(const RoundedComplex& z, expr::AngleMode mode);
RoundedComplex arccosine(const RoundedComplex& z, expr::AngleMode mode);
RoundedComplex arctangent(const RoundedComplex& z, expr::AngleMode mode);

// `value` in the place of `same.value`: what the functions of real numbers give (arithmetic.hpp),
// which know that sin(30°) is 0.5, with the error that is known from here.
RoundedComplex with_real_value(double value, const RoundedComplex& same);
// `value` is base^exponent, three real numbers.
RoundedComplex real_power(double value, const RoundedComplex& base, const RoundedComplex& exponent);

}  // namespace calc::sheet
