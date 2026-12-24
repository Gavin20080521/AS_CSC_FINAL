#pragma once

// Only for the files of this library.

#include <optional>
#include <vector>

#include "calc/expr/trig.hpp"
#include "calc/sheet/evaluator.hpp"
#include "calc/sheet/points.hpp"

namespace calc::sheet {

// An equation: left = right, the difference left - right and its derivative, if that is not too
// long (else nullptr). Prepared with the unknown as their parameter.
struct Sides {
    const Prepared& left;
    const Prepared& right;
    const Prepared& difference;
    const Prepared* slope;
};

// Beyond this, x has no digits left for a place such as 5000 in ln(x - 5000).
inline constexpr double kFarthestPlace = 1e15;

// The places between `from` and `to`, which can be infinite, that need a closer look than values at
// equal distances give: 0, the ends, and those where the formula says that something narrow can be
// (places.hpp).
struct Places {
    std::vector<double> close;   // those closest to 0, sorted
    std::vector<double> others;  // more of them, as tan(x) has: only looked at quickly
    double width = 0;            // they are this close to 0: farther away there are too many, or
                                 // it is kFarthestPlace
};
Places places_to_look_at(const Prepared& difference, expr::AngleMode angle_mode, double from,
                         double to);

// The pieces beside `places` that with_zeros_beside() looks at from there: ten steps of the closest
// one of `searches` on both sides.
std::vector<Piece> pieces_beside(const Places& places, const std::vector<Search>& searches,
                                 double from, double to);

// Those of `found` that are solutions and not only rounding, if zeros_of() (points.hpp) has found
// too many: in degrees, cos(x) = 1 + 1/x^2 seems to have one at each 360k that is far enough from
// 0. Nothing if there are too many that are.
std::optional<std::vector<double>> solutions_among(const std::vector<double>& found,
                                                   const Sides& sides, expr::AngleMode angle_mode,
                                                   const Places& places,
                                                   const std::vector<Search>& searches, double from,
                                                   double to);

// All solutions between `from` and `to`, sorted; or that there are too many. zeros_of()
// (points.hpp) has `found` some of them with the values of `searches`, which are at equal distances
// and have 16 digits. Here the difference of the sides is calculated with all its digits
// (near.hpp):
// - On both sides of each place, at distances that become smaller and smaller by the same factor (a
//   ray): the solution of ln(x) = -10 is 0.0000454, and that of 1/(x - 500) = 1000 is 500.001.
// - Farther away than the searches, at distances from 0 that become larger and larger: that of
//   ln(x) = 20 is 4.85·10^8. If the widest search has found some in its outer half, also at equal
//   distances, until there are none: 5000 cos(√x) = x has 23.
// - On both sides of each solution, for others less than a step of a search away.
//
// What is only rounding is left out of `found`: the two sides of e^x - x - 1 = 10^-20 seem to be
// equal at many x near 0, those of (x^2 - 1)/(x - 1) = 2 next to 1, where the left one has no
// value, and those of e^(-1/x) = 0 where e^(-1/x) is too small for a double. Where the sides are
// almost equal around a solution, as ln(x) and (x - 1) - (x - 1)^2/2 are around 1, it is the number
// that is meant, or only the digits of it that are known.
//
// There are too many if there are solutions beside so many places, or so far out, or in a row up to
// where the numbers are too large for a double, that there are most likely more that would be
// missing: 1/sin(ln(x)) = x and e^(x^2) sin(x) = 1.
Zeros with_zeros_beside(const std::vector<double>& found, const Sides& sides,
                        expr::AngleMode angle_mode, const Places& places,
                        const std::vector<Search>& searches, double from, double to);

}  // namespace calc::sheet
