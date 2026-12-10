#pragma once

#include <optional>

namespace calc::expr {

// The unit of angles: of x in sin(x), cos(x) and tan(x), and of the results of asin, acos
// and atan. calc starts in radians; :mode deg and :mode rad change the unit.
enum class AngleMode { Radians, Degrees };

// Beyond this size, an x in radians never counts as a multiple of pi (rule N15).
inline constexpr double kMaxSnappedRadians = 1e6;

// sin(x), cos(x) and tan(x), with x in `mode` (rules N14-N16 in docs/01-requirements.md).
//
// In degrees, whole turns and quarter turns are taken off x exactly before it is converted to
// radians, so sin(180) and cos(90) are exactly 0, and sin(30) is exactly 0.5 (N14).
//
// In radians, an x that is within its own rounding error of a multiple of pi has a sine of
// exactly 0, and an x within its rounding error of an odd multiple of pi/2 has a cosine of
// exactly 0 (N15). So sin(pi) is 0, although the double pi is 1.2e-16 less than π.
double sine(double x, AngleMode mode);
double cosine(double x, AngleMode mode);
// Nothing where tan(x) is undefined: where cos(x) is 0, at the odd multiples of 90 degrees
// or of pi/2 (N16).
std::optional<double> tangent(double x, AngleMode mode);

// asin(y), acos(y) and atan(y), in `mode` (rule N17). asin and acos need -1 <= y <= 1. In
// degrees, the inputs whose results are whole numbers of degrees give them exactly, such as
// asin(0.5) = 30.
double arcsine(double y, AngleMode mode);
double arccosine(double y, AngleMode mode);
double arctangent(double y, AngleMode mode);

}  // namespace calc::expr
