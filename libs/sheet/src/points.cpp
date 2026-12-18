#include "calc/sheet/points.hpp"

#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>
#include <optional>
#include <utility>

namespace calc::sheet {
namespace {

constexpr double kNoValue = std::numeric_limits<double>::quiet_NaN();

// A change of y that is this much smaller than the height of the graph is rounding.
constexpr double kTiny = 1e-9;

// How often the part between two values is cut in half to find a point: until x has no more digits.
constexpr int kHalvings = 80;
// ... and to find the end of a curve such as √x, which can be very close to 0.
constexpr int kEndHalvings = 1100;

using Function = std::function<double(double)>;

double value_of(const Prepared& f, expr::AngleMode angle_mode, double x) {
    const auto y = evaluate(f, angle_mode, x);
    return y ? *y : kNoValue;
}

struct Top {
    double x = 0;
    double y = 0;
    bool maximum = false;
};

// Finds where a function is 0, and where it is highest and lowest, between values at equal
// distances: the function of a curve, or the difference of two curves.
class Finder {
  public:
    Finder(Function value, Function slope, const Search& search)
        : value_(std::move(value)),
          slope_(std::move(slope)),
          step_((search.to - search.from) / static_cast<double>(search.count - 1)),
          tiny_(kTiny * search.y_scale) {
        for (std::size_t i = 0; i < search.count; ++i) {
            double x = search.from + step_ * static_cast<double>(i);
            if (std::fabs(x) < 1e-9 * step_) x = 0;  // as in trace(): many curves end at 0
            xs_.push_back(x);
            ys_.push_back(value_(x));
        }
        // Where the function is as good as 0 at two values next to each other, it is 0 along a
        // piece, or rounding makes it wave around 0: what is found there is no point of its own.
        flat_.assign(search.count, false);
        for (std::size_t i = 0; i + 1 < search.count; ++i) {
            if (small(ys_[i]) && small(ys_[i + 1])) flat_[i] = flat_[i + 1] = true;
        }
    }

    // The x where the function is 0: where it changes sign, and, if `ends`, where it ends at 0, as
    // √x does at 0. Not where it only touches 0: see tops().
    std::vector<double> zeros(bool ends) const {
        std::vector<double> found;
        for (std::size_t i = 0; i < xs_.size(); ++i) {
            if (flat_[i]) continue;
            if (ys_[i] == 0) {
                found.push_back(xs_[i]);
                continue;
            }
            if (i + 1 == xs_.size() || flat_[i + 1]) continue;
            const double a = ys_[i];
            const double b = ys_[i + 1];
            if (std::isnan(a) != std::isnan(b)) {
                if (ends) add(found, zero_at_end(i));
            } else if (!std::isnan(a) && b != 0 && (a < 0) != (b < 0)) {
                add(found, sign_change(i));
            }
        }
        return found;
    }

    // The maxima and minima.
    std::vector<Top> tops() const {
        std::vector<Top> found;
        for (std::size_t i = 1; i + 1 < xs_.size(); ++i) {
            const double before = ys_[i - 1];
            const double here = ys_[i];
            const double after = ys_[i + 1];
            if (std::isnan(before) || std::isnan(here) || std::isnan(after)) continue;
            const bool maximum = here >= before && here >= after && (here > before || here > after);
            const bool minimum = here <= before && here <= after && (here < before || here < after);
            if (maximum || minimum) {
                if (const std::optional<Top> top = top_near(i, maximum)) found.push_back(*top);
            }
        }
        return found;
    }

    double value(double x) const { return value_(x); }
    double step() const { return step_; }
    double tiny() const { return tiny_; }

  private:
    bool small(double y) const { return std::fabs(y) <= tiny_; }

    static void add(std::vector<double>& found, std::optional<double> x) {
        if (x) found.push_back(*x);
    }

    // As in trace(): x that is 0 except for rounding is 0.
    double tidy(double x) const { return std::fabs(x) < 1e-9 * step_ ? 0 : x; }

    // Where the function changes sign between values i and i + 1. Nothing if it jumps there, as
    // tan(x) does at 90°: then y stays far from 0 however closely it is looked at.
    std::optional<double> sign_change(std::size_t i) const {
        double a = xs_[i];
        double b = xs_[i + 1];
        double ya = ys_[i];
        double yb = ys_[i + 1];
        for (int k = 0; k < kHalvings; ++k) {
            const double middle = a + (b - a) / 2;
            if (middle <= a || middle >= b) break;  // no more digits
            const double y = value_(middle);
            if (std::isnan(y)) return std::nullopt;  // a hole, as 1/x has at 0
            if (y == 0) return tidy(middle);
            if ((y < 0) == (ya < 0)) {
                a = middle;
                ya = y;
            } else {
                b = middle;
                yb = y;
            }
        }
        const bool left = std::fabs(ya) <= std::fabs(yb);
        const double start = std::max(std::fabs(ys_[i]), std::fabs(ys_[i + 1]));
        if (std::fabs(left ? ya : yb) > std::max(tiny_, 1e-6 * start)) return std::nullopt;
        return tidy(left ? a : b);
    }

    // Where the function ends between values i and i + 1, if it is 0 there.
    std::optional<double> zero_at_end(std::size_t i) const {
        const bool ends_after = std::isnan(ys_[i + 1]);
        double inside = ends_after ? xs_[i] : xs_[i + 1];
        double outside = ends_after ? xs_[i + 1] : xs_[i];
        double y = ends_after ? ys_[i] : ys_[i + 1];
        const double start = std::fabs(y);
        for (int k = 0; k < kEndHalvings; ++k) {
            const double middle = inside + (outside - inside) / 2;
            if (middle == inside || middle == outside) break;
            const double here = value_(middle);
            if (std::isnan(here)) {
                outside = middle;
                continue;
            }
            inside = middle;
            y = here;
            if (std::fabs(y) > 2 * start) return std::nullopt;  // it goes away from 0, as ln(x)
        }
        if (std::fabs(y) > std::max(tiny_, 1e-3 * start)) return std::nullopt;
        return tidy(inside);
    }

    // The highest (or lowest) point near value i, which is higher (lower) than the values next to
    // it. Nothing if that is only a jump, or a piece where the function stays the same.
    std::optional<Top> top_near(std::size_t i, bool maximum) const {
        const double sign = maximum ? 1 : -1;
        const auto height = [&](double x) {
            const double y = value_(x);
            return std::isnan(y) ? -std::numeric_limits<double>::infinity() : sign * y;
        };
        // Golden section search: each step keeps the part where the top is, 0.618 as long.
        constexpr double kGolden = 0.6180339887498949;
        double a = xs_[i - 1];
        double b = xs_[i + 1];
        double c = b - kGolden * (b - a);
        double d = a + kGolden * (b - a);
        double hc = height(c);
        double hd = height(d);
        for (int k = 0; k < kHalvings && a < c && c < d && d < b; ++k) {
            if (hc >= hd) {
                b = d;
                d = c;
                hd = hc;
                c = b - kGolden * (b - a);
                hc = height(c);
            } else {
                a = c;
                c = d;
                hc = hd;
                d = a + kGolden * (b - a);
                hd = height(d);
            }
        }
        double x = hc >= hd ? c : d;
        if (height(xs_[i]) > height(x)) x = xs_[i];
        const double exact = sharpen(x, maximum);
        if (height(exact) >= height(x) - tiny_) x = exact;
        x = tidy(x);
        const double y = value_(x);
        if (std::isnan(y)) return std::nullopt;

        // A top: the function goes down on both sides, and more than rounding on one of them.
        const double left = drop(i, -1, sign, sign * y);
        const double right = drop(i, 1, sign, sign * y);
        if (left <= 0 || right <= 0 || std::max(left, right) <= tiny_) return std::nullopt;

        // Not a jump: close to the top, y comes closer to it the closer x is. (At a pole it does
        // not, and at a jump it stays as far away.)
        const double h = step_ / 1024;
        for (const double side : {-1.0, 1.0}) {
            const double near = value_(x + side * h);
            const double nearer = value_(x + side * h / 16);
            if (std::isnan(near) || std::isnan(nearer)) return std::nullopt;
            if (sign * near > sign * y) return std::nullopt;
            const double far_change = std::fabs(near - y);
            if (far_change > tiny_ && std::fabs(nearer - y) > far_change / 4) return std::nullopt;
        }
        return Top{x, y, maximum};
    }

    // How far the function goes down (sign 1) or up (sign -1) from `top`, going from value i in
    // `direction` as long as it keeps going that way.
    double drop(std::size_t i, int direction, double sign, double top) const {
        double last = top;
        std::size_t j = i;
        while (direction < 0 ? j > 0 : j + 1 < ys_.size()) {
            j = direction < 0 ? j - 1 : j + 1;
            const double y = sign * ys_[j];
            if (std::isnan(y) || y > last) break;
            last = y;
        }
        return top - last;
    }

    // At the top of a smooth curve the slope changes sign: halving where it does finds x to the
    // last digit, which the golden section search does not.
    double sharpen(double x, bool maximum) const {
        const double width = step_ / 64;
        double a = x - width;
        double b = x + width;
        double slope_a = slope_(a);
        const double slope_b = slope_(b);
        if (!(maximum ? slope_a > 0 && slope_b < 0 : slope_a < 0 && slope_b > 0)) return x;
        for (int k = 0; k < kHalvings; ++k) {
            const double middle = a + (b - a) / 2;
            if (middle <= a || middle >= b) break;
            const double slope = slope_(middle);
            if (std::isnan(slope) || slope == 0) return middle;  // a corner, as |x| has at 0
            if ((slope > 0) == (slope_a > 0)) {
                a = middle;
                slope_a = slope;
            } else {
                b = middle;
            }
        }
        return a + (b - a) / 2;
    }

    Function value_;
    Function slope_;
    double step_;
    double tiny_;
    std::vector<double> xs_;
    std::vector<double> ys_;
    std::vector<bool> flat_;
};

// Sorted by x, each point once, and none of a kind that has too many.
std::vector<SpecialPoint> tidy(std::vector<SpecialPoint> points, double step) {
    std::ranges::sort(points, [](const SpecialPoint& a, const SpecialPoint& b) {
        return a.kind != b.kind ? a.kind < b.kind : a.x < b.x;
    });
    std::vector<SpecialPoint> kept;
    for (const SpecialPoint& point : points) {
        if (!kept.empty() && kept.back().kind == point.kind &&
            point.x - kept.back().x < step / 1000) {
            continue;  // found twice
        }
        kept.push_back(point);
    }
    for (const PointKind kind :
         {PointKind::Zero, PointKind::Maximum, PointKind::Minimum, PointKind::Intersection}) {
        const auto count = std::ranges::count(kept, kind, &SpecialPoint::kind);
        if (static_cast<std::size_t>(count) > kMostPoints) {
            std::erase_if(kept, [kind](const SpecialPoint& point) { return point.kind == kind; });
        }
    }
    std::ranges::stable_sort(kept, {}, &SpecialPoint::x);
    return kept;
}

Function slope_function(const Prepared* slope, expr::AngleMode angle_mode) {
    if (slope == nullptr || !slope->expression) return [](double) { return kNoValue; };
    return [slope, angle_mode](double x) { return value_of(*slope, angle_mode, x); };
}

}  // namespace

std::vector<SpecialPoint> special_points(const Prepared& f, const Prepared* slope,
                                         expr::AngleMode angle_mode, const Search& search) {
    if (search.count < 3 || !(search.from < search.to)) return {};
    const Finder finder([&f, angle_mode](double x) { return value_of(f, angle_mode, x); },
                        slope_function(slope, angle_mode), search);
    std::vector<SpecialPoint> points;
    for (const double x : finder.zeros(true)) points.push_back({.x = x, .kind = PointKind::Zero});
    for (const Top& top : finder.tops()) {
        const PointKind kind = top.maximum ? PointKind::Maximum : PointKind::Minimum;
        points.push_back({.x = top.x, .y = top.y, .kind = kind});
        if (std::fabs(top.y) <= finder.tiny()) {  // it touches the x axis
            points.push_back({.x = top.x, .kind = PointKind::Zero});
        }
    }
    return tidy(std::move(points), finder.step());
}

std::vector<SpecialPoint> intersections(const Prepared& f, const Prepared* f_slope,
                                        const Prepared& g, const Prepared* g_slope,
                                        expr::AngleMode angle_mode, const Search& search) {
    if (search.count < 3 || !(search.from < search.to)) return {};
    const Function slope_f = slope_function(f_slope, angle_mode);
    const Function slope_g = slope_function(g_slope, angle_mode);
    const Finder finder(
        [&f, &g, angle_mode](double x) {
            return value_of(f, angle_mode, x) - value_of(g, angle_mode, x);
        },
        [&slope_f, &slope_g](double x) { return slope_f(x) - slope_g(x); }, search);
    std::vector<double> crossings = finder.zeros(false);
    for (const Top& top : finder.tops()) {
        if (std::fabs(top.y) <= finder.tiny()) crossings.push_back(top.x);  // they touch
    }
    std::vector<SpecialPoint> points;
    for (const double x : crossings) {
        const double y = value_of(f, angle_mode, x);
        if (!std::isnan(y)) points.push_back({.x = x, .y = y, .kind = PointKind::Intersection});
    }
    return tidy(std::move(points), finder.step());
}

}  // namespace calc::sheet
