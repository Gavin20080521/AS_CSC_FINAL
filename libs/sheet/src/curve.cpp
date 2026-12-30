#include "calc/sheet/curve.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace calc::sheet {
namespace {

constexpr double kNoValue = std::numeric_limits<double>::quiet_NaN();

// How often the part between two points is cut in half to find an end or a jump. 40 times makes it
// 10^12 times smaller, and less than that only where x has no more digits.
constexpr int kHalvings = 40;

class Tracer {
  public:
    Tracer(const Prepared& f, expr::AngleMode angle_mode, double smallest_jump)
        : f_(&f), angle_mode_(angle_mode), smallest_jump_(smallest_jump) {}

    Point at(double x) const {
        const auto y = evaluate(*f_, angle_mode_, x);
        return {x, y ? *y : kNoValue};
    }

    void add(Point point) { points_.push_back(point); }

    // Adds what is between two points next to each other, if the curve is not in one piece there.
    void add_between(Point a, Point b) {
        if (std::isnan(a.y) && std::isnan(b.y)) return;
        if (std::isnan(b.y)) {
            add(end_of_curve(a, b));
        } else if (std::isnan(a.y)) {
            add(end_of_curve(b, a));
        } else if (std::fabs(b.y - a.y) > smallest_jump_) {
            add_jump(a, b);
        }
    }

    std::vector<Point> take() { return std::move(points_); }

  private:
    // The last point of the curve on the way from `inside`, where it has a value, to `outside`,
    // where it has none.
    Point end_of_curve(Point inside, Point outside) const {
        for (int i = 0; i < kHalvings; ++i) {
            const Point middle = at(inside.x + (outside.x - inside.x) / 2);
            (std::isnan(middle.y) ? outside : inside) = middle;
        }
        return inside;
    }

    // Looks closer and closer at the place between `a` and `b` where y changes most. If the curve
    // is only steep there, y changes less and less. At a jump it does not, and near the pole of 1/x
    // it changes more and more.
    void add_jump(Point a, Point b) {
        const double enough = std::fabs(b.y - a.y) / 4;
        for (int i = 0; i < kHalvings; ++i) {
            const Point middle = at(a.x + (b.x - a.x) / 2);
            if (std::isnan(middle.y)) {  // for example exactly at the pole
                add(end_of_curve(a, middle));
                add(middle);
                add(end_of_curve(b, middle));
                return;
            }
            (std::fabs(middle.y - a.y) > std::fabs(b.y - middle.y) ? b : a) = middle;
            if (std::fabs(b.y - a.y) < enough) return;
        }
        add(a);
        add({b.x, kNoValue});
        add(b);
    }

    const Prepared* f_;
    expr::AngleMode angle_mode_;
    double smallest_jump_;
    std::vector<Point> points_;
};

// Whether the curve goes on forever near `point`, the highest or the lowest of many that are `step`
// apart. Then y gets much farther from `middle` when x comes closer and closer to the right place.
bool goes_to_infinity(const Prepared& f, expr::AngleMode angle_mode, Point point, double step,
                      double middle) {
    const double sign = point.y < middle ? -1 : 1;
    const auto distance = [&](double x) {
        const auto y = evaluate(f, angle_mode, x);
        return y ? sign * (*y - middle) : -std::numeric_limits<double>::infinity();
    };
    const double start = sign * (point.y - middle);
    // The point can already be at the right place, except for rounding. Then y is much smaller
    // everywhere around it.
    const double near = step / 1000;
    if (std::max(distance(point.x - near), distance(point.x + near)) < start / 10) return true;

    double farthest = start;
    for (int i = 0; i < kHalvings; ++i) {
        step /= 2;
        for (const double x : {point.x - step, point.x + step}) {
            if (const double here = distance(x); here > farthest) {
                farthest = here;
                point.x = x;
                break;
            }
        }
    }
    return farthest > 10 * start;
}

}  // namespace

std::vector<Point> trace(const Prepared& f, expr::AngleMode angle_mode, double from, double to,
                         std::size_t count, double smallest_jump) {
    Tracer tracer(f, angle_mode, smallest_jump);
    const double step = (to - from) / static_cast<double>(count - 1);
    Point last = tracer.at(from);
    tracer.add(last);
    for (std::size_t i = 1; i < count; ++i) {
        double x = from + step * static_cast<double>(i);
        // Only rounding keeps this x from being 0, where many curves have a pole or an end.
        if (std::fabs(x) < 1e-9 * step) x = 0;
        const Point next = tracer.at(x);
        tracer.add_between(last, next);
        tracer.add(next);
        last = next;
    }
    return tracer.take();
}

std::vector<Point> dots(const Prepared& f, expr::AngleMode angle_mode, double from, double to,
                        std::size_t most) {
    const double step = std::max(1.0, std::ceil((to - from) / static_cast<double>(most)));
    std::vector<Point> points;
    for (double x = std::ceil(from / step) * step; x <= to; x += step) {
        if (points.size() >= most || x + step == x) break;  // so large that x has no more digits
        // Without the - of -0
        if (const auto y = evaluate(f, angle_mode, x + 0.0)) points.push_back({x + 0.0, *y});
    }
    return points;
}

std::optional<Range> good_range(const Prepared& f, expr::AngleMode angle_mode, double from,
                                double to) {
    constexpr int kSamples = 500;
    const double step = (to - from) / kSamples;
    std::vector<Point> points;
    for (int i = 0; i <= kSamples; ++i) {
        const double x = from + step * i;
        if (const auto y = evaluate(f, angle_mode, x)) points.push_back({x, *y});
    }
    if (points.empty()) return std::nullopt;
    std::ranges::sort(points, {}, &Point::y);
    Range range{points.front().y, points.back().y};

    // The middle 80 % of the values show how large the curve is. An end that goes to infinity is
    // shown for twice that size.
    const std::size_t tenth = points.size() / 10;
    const double low = points[tenth].y;
    const double high = points[points.size() - 1 - tenth].y;
    const double size = high - low;
    const double middle = low + size / 2;
    if (goes_to_infinity(f, angle_mode, points.back(), step, middle)) {
        range.high = std::min(range.high, high + 2 * size);
    }
    if (goes_to_infinity(f, angle_mode, points.front(), step, middle)) {
        range.low = std::max(range.low, low - 2 * size);
    }
    return range;
}

}  // namespace calc::sheet
