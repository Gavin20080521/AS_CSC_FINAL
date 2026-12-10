#include "calc/expr/trig.hpp"

#include <cmath>
#include <limits>
#include <numbers>
#include <span>

namespace calc::expr {
namespace {

using std::numbers::pi;

// ----- Degrees (rule N14) -----

struct SinCos {
    double sin;
    double cos;
};

// sin and cos of an angle from 0 to 45 degrees. 30 and 45 degrees give the doubles nearest to
// the exact values: 0.5 is exact, and half of the double nearest to sqrt(3) or sqrt(2) is
// the double nearest to half of it. Every other angle is converted to radians; 0 gives
// sin 0 and cos 1 exactly.
SinCos sin_cos_up_to_45_degrees(double degrees) {
    if (degrees == 30) return {0.5, std::numbers::sqrt3 / 2};
    if (degrees == 45) return {std::numbers::sqrt2 / 2, std::numbers::sqrt2 / 2};
    const double radians = degrees * (pi / 180);
    return {std::sin(radians), std::cos(radians)};
}

// sin and cos of x degrees. Every step before the conversion to radians is exact, so the
// whole turns and quarter turns in x add no rounding error. Converting x itself to radians
// would: sin(180 * (pi / 180)) is 1.2e-16, not 0.
SinCos sin_cos_degrees(double x) {
    // Take off whole turns: 0 <= r < 360. fmod is always exact.
    const double r = std::fmod(std::fabs(x), 360.0);
    // Take off quarter turns: r = 90 * quarters + d, with 0 <= d < 90. The subtraction is
    // exact because r is at least 90 * quarters and at most twice that (Sterbenz lemma).
    const int quarters = r < 90 ? 0 : r < 180 ? 1 : r < 270 ? 2 : 3;
    const double d = r - 90.0 * quarters;

    SinCos result{};
    if (d <= 45) {
        result = sin_cos_up_to_45_degrees(d);
    } else {
        // sin(d) = cos(90 - d) and cos(d) = sin(90 - d). 90 - d is exact for the same reason.
        const SinCos complement = sin_cos_up_to_45_degrees(90 - d);
        result = {complement.cos, complement.sin};
    }
    // Add the quarter turns back: each one turns (sin, cos) into (cos, -sin).
    for (int i = 0; i < quarters; ++i) result = {result.cos, -result.sin};
    if (x < 0) result.sin = -result.sin;  // sin(-x) = -sin(x) and cos(-x) = cos(x)
    return result;
}

// ----- Radians (rule N15) -----

// The distance from x to the next double away from 0: how far x can be from the number it
// stands for after one rounding.
double gap_at(double x) {
    const double size = std::fabs(x);
    return std::nextafter(size, std::numeric_limits<double>::infinity()) - size;
}

// Near a multiple of pi, |sin(x)| is the distance from x to that multiple, and near an odd
// multiple of pi/2, |cos(x)| is the distance from x to it (they differ by less than 1 part
// in 10^20 at the distances that matter here). A distance less than the gap at x is within
// the rounding error of x, as in sin(pi), so x is taken to be that multiple and `value` to
// be exactly 0. Above kMaxSnappedRadians the gaps are over 1.1e-10 and keep growing, and
// ordinary numbers would start to be caught too.
double snap_to_zero(double value, double x) {
    if (std::fabs(x) <= kMaxSnappedRadians && std::fabs(value) < gap_at(x)) return 0;
    return value;
}

// ----- Inverse functions (rule N17) -----

// An input whose result is a whole number of degrees. By Niven's theorem, these are the
// only inputs with a result that is a rational number of degrees.
struct ExactDegrees {
    double input;
    double degrees;
};

constexpr ExactDegrees kExactArcsine[] = {{-1, -90}, {-0.5, -30}, {0, 0}, {0.5, 30}, {1, 90}};
constexpr ExactDegrees kExactArccosine[] = {{-1, 180}, {-0.5, 120}, {0, 90}, {0.5, 60}, {1, 0}};
constexpr ExactDegrees kExactArctangent[] = {{-1, -45}, {0, 0}, {1, 45}};

// The result of an inverse function in `mode`: `radians`, or that converted to degrees.
// Converting can be off by a few units in the last digit (asin(0.5) would be
// 29.999999999999996), so the inputs in `exact` give their exact results instead.
double inverse_result(double y, double radians, AngleMode mode,
                      std::span<const ExactDegrees> exact) {
    if (mode == AngleMode::Radians) return radians;
    for (const ExactDegrees& known : exact) {
        if (y == known.input) return known.degrees;
    }
    return radians * (180 / pi);
}

}  // namespace

double sine(double x, AngleMode mode) {
    if (mode == AngleMode::Degrees) return sin_cos_degrees(x).sin;
    return snap_to_zero(std::sin(x), x);
}

double cosine(double x, AngleMode mode) {
    if (mode == AngleMode::Degrees) return sin_cos_degrees(x).cos;
    return snap_to_zero(std::cos(x), x);
}

std::optional<double> tangent(double x, AngleMode mode) {
    if (mode == AngleMode::Degrees) {
        const SinCos value = sin_cos_degrees(x);
        if (value.cos == 0) return std::nullopt;  // the odd multiples of 90
        return value.sin / value.cos;             // tan(45) is exactly 1
    }
    if (cosine(x, mode) == 0) return std::nullopt;  // the odd multiples of pi/2
    if (sine(x, mode) == 0) return 0.0;             // the multiples of pi
    return std::tan(x);
}

double arcsine(double y, AngleMode mode) {
    return inverse_result(y, std::asin(y), mode, kExactArcsine);
}

double arccosine(double y, AngleMode mode) {
    return inverse_result(y, std::acos(y), mode, kExactArccosine);
}

double arctangent(double y, AngleMode mode) {
    return inverse_result(y, std::atan(y), mode, kExactArctangent);
}

}  // namespace calc::expr
