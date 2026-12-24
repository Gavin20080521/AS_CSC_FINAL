#pragma once

#include <cstdint>
#include <optional>

#include "calc/expr/trig.hpp"
#include "calc/sheet/evaluator.hpp"

namespace calc::sheet {

// The value of an expression at place + distance with all its digits, however small the distance
// is; NaN if there is none. evaluate() loses them where numbers that are almost the same are
// subtracted: at a distance of 10^-12 from √2, x^2 - 2 is 2.000000000002828 - 2, and only 4 of the
// 16 digits are left. That matters for 1/√(x^2 - 2), which is large there, and so for its integral.
//
// So each part of the expression is calculated as two numbers: its value at the place, and how
// much it changes from there. At √2, x^2 is 2 and changes by distance·(2√2 + distance), so x^2 - 2
// is 0 and changes by the same, which has all its digits.
//
// A place is a double, which can only be next to √2 or π.
enum class Place {
    // Exactly that double: 2 - x^2 is -2.7·10^-16 at 1.4142135623730951.
    Itself,
    // The number next to it that is meant. A part that is 0 at the double up to the rounding of its
    // numbers is taken to be exactly 0: 2 - x^2 at √2, sin(x) at π, 3x - 1 at 1/3.
    Meant
};
// What a part becomes that is not 0 but too small for a double, as e^-1000 is.
enum class TooSmall {
    // The smallest double with its sign. √(e^x) has a value there, and x^3 is not 0 next to 0.
    Smallest,
    // 0, as for evaluate(). In an integral, x^10 e^-x is nothing at 10^27, and not 10^270 times the
    // smallest double.
    Zero
};
double evaluate_near(const Prepared& prepared, expr::AngleMode angle_mode, double place,
                     double distance, Place kind = Place::Meant,
                     TooSmall too_small = TooSmall::Smallest);

// Whether that value is more than rounding, so that its sign is known. The value is calculated
// again three times, with the last digits of each part of the expression changed at random: the
// results are almost the same then. (This is known as stochastic arithmetic.) False for 0 and for
// no value.
bool is_known_near(const Prepared& prepared, expr::AngleMode angle_mode, double place,
                   double distance, Place kind = Place::Meant);

// Whether a part of the expression is too small for a double there, as e^x is at -1000. Then the
// value can be anything, as that of e^x/e^(x - 1) is; or it does not matter, as in 1 + e^x.
bool is_too_small_near(const Prepared& prepared, expr::AngleMode angle_mode, double place,
                       double distance);

// Whether an angle in the expression is so large there that it has no digits left, as x^2 is at
// 10^20. Then its sine can be anything.
bool has_lost_angle(const Prepared& prepared, expr::AngleMode angle_mode, double place,
                    double distance);

// The value again, with other numbers of the same sign, chosen at random, for the parts that are
// too small: to see whether it depends on them. The seeds 1, 2 and 3 stand for small, larger and
// the largest ones, up to 10^-284.
double evaluate_with_others(const Prepared& prepared, expr::AngleMode angle_mode, double place,
                            double distance, std::uint32_t seed);

// Whether the expression is 0 at the double x, as far as 30 digits can tell: 0, or nothing but
// rounding. Nothing if it has no value there, or if a part of it is too small for a double.
std::optional<bool> is_zero_at(const Prepared& prepared, expr::AngleMode angle_mode, double x);

// The change alone, from the place to place + distance; NaN if there is no value at one of them.
// Its sign for a tiny distance says whether the curve rises or falls at the place.
double change_near(const Prepared& prepared, expr::AngleMode angle_mode, double place,
                   double distance, Place kind = Place::Meant);

}  // namespace calc::sheet
