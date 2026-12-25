#pragma once

#include <cstddef>
#include <vector>

#include "calc/expr/trig.hpp"
#include "calc/sheet/evaluator.hpp"

namespace calc::sheet {

enum class PointKind { Zero, Maximum, Minimum, Intersection };

// A point that the graph marks (docs/07-mac-app.md, section 3, step 19).
struct SpecialPoint {
    double x = 0;
    double y = 0;  // exactly 0 for a zero
    PointKind kind = PointKind::Zero;
    std::size_t line = 0;   // the line of the curve, for Sheet::points()
    std::size_t other = 0;  // the line of the other curve of an intersection
};

// Where to look, and how closely.
struct Search {
    double from = 0;  // x
    double to = 0;
    std::size_t count = 0;  // values at equal distances, at least 3: the points between two of them
                            // are found, if the curve has only one there
    double y_scale = 1;     // the height of the graph: a change of y that is 10^9 times smaller
                            // does not count
};

// A curve y = f(x) in a search. Its values at the x of the search are calculated once, however many
// other curves it is compared with. `slope` is the derivative of f, if there is one (see
// derivative.hpp): it finds the x of a maximum more exactly. Neither is copied.
struct SearchedCurve {
    const Prepared* f = nullptr;
    const Prepared* slope = nullptr;
    std::vector<double> values{};  // NaN where there is none
};
SearchedCurve searched_curve(const Prepared& f, const Prepared* slope, expr::AngleMode angle_mode,
                             const Search& search);

// The zeros, maxima and minima of the curve, sorted by x.
//
// A curve that touches the x axis, as x^2 does, has a zero there that is also a minimum. A jump,
// as tan(x) and 1/x have, is never a zero, a maximum or a minimum. A curve that has more than
// kMostPoints points of one kind waves too fast to mark them: then it has none of that kind.
std::vector<SpecialPoint> special_points(const SearchedCurve& curve, expr::AngleMode angle_mode,
                                         const Search& search);

// Where two curves of the same search cross or touch, sorted by x. Curves that are the same along
// a part of the search have no points there.
std::vector<SpecialPoint> intersections(const SearchedCurve& f, const SearchedCurve& g,
                                        expr::AngleMode angle_mode, const Search& search);

inline constexpr std::size_t kMostPoints = 64;

// Where left = right, for an equation that has no formula for its solutions (step 20): where
// left - right changes sign, where it ends at 0, as √x does, and where it only touches 0, as
// cos(x) - 1 does. What counts is the difference relative to the size of the sides, so sides that
// are the same to 9 digits are equal, however large they are, as x^100 and 2 are near 1.007.
// `slope` is the derivative of left - right, if there is one: it finds a touching 0 to the last
// digit, and the zeros next to a pole, as tan(x) - x has them. The y_scale of `search` is not used.
//
// The pieces `beside` are left to the caller, which looks at them more closely (zeros_beside.hpp),
// or has done so with a narrower search: what is hidden there, next to a pole or a hole, does not
// have to be found.
struct Piece {
    double from = 0;
    double to = 0;
};
struct Zeros {
    std::vector<double> xs{};       // sorted
    std::vector<double> rounded{};  // those of them that are only the digits that are known
    bool too_many = false;          // more than kMostPoints; no xs if there are more than those,
                                    // too close together to be found
};
Zeros zeros_of(const Prepared& left, const Prepared& right, const Prepared* slope,
               expr::AngleMode angle_mode, const Search& search,
               const std::vector<Piece>& beside = {});

}  // namespace calc::sheet
