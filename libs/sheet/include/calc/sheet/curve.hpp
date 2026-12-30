#pragma once

#include <cstddef>
#include <optional>
#include <vector>

#include "calc/expr/trig.hpp"
#include "calc/sheet/evaluator.hpp"

namespace calc::sheet {

struct Point {
    double x = 0;
    double y = 0;
};

// The points of the curve y = f(x) from x = `from` to x = `to`, for a window to connect with
// straight lines. A point whose y is NaN ends a piece of the curve.
//
// There are `count` points at equal distances, at least 2. More are added where the curve has an
// end, so that √x really starts at 0, and where it jumps, as 1/x and tan(x) do: one on each side of
// the jump, and one with NaN between them. A change of y below `smallest_jump` is too small to see
// and is never looked at closely.
std::vector<Point> trace(const Prepared& f, expr::AngleMode angle_mode, double from, double to,
                         std::size_t count, double smallest_jump);

// The points of a curve that has only whole numbers x (CurveShape::Dots), from x = `from` to
// x = `to`: all of them, or if they are more than `most`, each second one, each third one and so
// on.
std::vector<Point> dots(const Prepared& f, expr::AngleMode angle_mode, double from, double to,
                        std::size_t most);

struct Range {
    double low = 0;
    double high = 0;
};

// The y to show for x from `from` to `to`, so that the curve can be seen well: all of it, but not
// the ends of curves such as 1/x and tan(x) that go on forever. Nothing if it has no values there.
std::optional<Range> good_range(const Prepared& f, expr::AngleMode angle_mode, double from,
                                double to);

}  // namespace calc::sheet
