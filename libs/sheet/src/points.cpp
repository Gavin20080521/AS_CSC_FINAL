#include "calc/sheet/points.hpp"

#include <algorithm>
#include <cmath>
#include <functional>
#include <initializer_list>
#include <limits>
#include <optional>
#include <utility>

#include "calc/sheet/bounds.hpp"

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
// Something that is true or false for the x from one number to another.
using Pieces = std::function<bool(double, double)>;

double value_of(const Prepared& f, expr::AngleMode angle_mode, double x) {
    const auto y = evaluate(f, angle_mode, x);
    return y ? *y : kNoValue;
}

// The x of value i of a search.
double x_of(const Search& search, std::size_t i) {
    const double step = (search.to - search.from) / static_cast<double>(search.count - 1);
    const double x = search.from + step * static_cast<double>(i);
    return std::fabs(x) < 1e-9 * step ? 0 : x;  // as in trace(): many curves end at 0
}

std::vector<double> values_of(const Function& f, const Search& search) {
    std::vector<double> values(search.count);
    for (std::size_t i = 0; i < search.count; ++i) values[i] = f(x_of(search, i));
    return values;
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
    // With `tidy`, an x found next to 0 is 0, as for a curve: equations check that themselves.
    Finder(const Function& value, Function slope, const Search& search, bool tidy = true)
        : Finder(value, std::move(slope), values_of(value, search), search, tidy) {}

    // With the values of the function at the x of the search.
    Finder(Function value, Function slope, std::vector<double> values, const Search& search,
           bool tidy = true)
        : value_(std::move(value)),
          slope_(std::move(slope)),
          step_((search.to - search.from) / static_cast<double>(search.count - 1)),
          tiny_(kTiny * search.y_scale),
          tidy_(tidy),
          ys_(std::move(values)) {
        for (std::size_t i = 0; i < search.count; ++i) xs_.push_back(x_of(search, i));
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

    // The maxima and minima. With `wanted`, only those between two x for which it is true. For an
    // equation, that leaves out the thousands that rounding makes in 1/x^2 - 6, where 1/x^2 is
    // tiny.
    std::vector<Top> tops(const Pieces& wanted = nullptr) const {
        std::vector<Top> found;
        for (std::size_t i = 1; i + 1 < xs_.size(); ++i) {
            const int side = top_side(i);
            if (side == 0 || (wanted && !wanted(xs_[i - 1], xs_[i + 1]))) continue;
            if (const std::optional<Top> top = top_near(i, side > 0)) found.push_back(*top);
        }
        return found;
    }

    // The x where the function touches 0 without changing sign: the maxima and minima that are 0.
    // The difference of two curves has many others, and looking for the exact top of each would
    // take most of the time, so those that are too far from 0 are left out first.
    std::vector<double> touches() const {
        std::vector<double> found;
        for (std::size_t i = 1; i + 1 < xs_.size(); ++i) {
            const int side = top_side(i);
            if (side == 0) continue;
            const double height = side * ys_[i];
            if (height > 2 * tiny_) continue;  // the top is at least as high
            // The top is higher than value i by 1/8 of the distance to the values next to it if
            // the curve is smooth, by 1/2 of it in a corner such as -|x|, by 1.4 times as much in
            // a tip such as -√|x|, at most. Only a peak much narrower than a step is higher.
            const double lowest = std::min(side * ys_[i - 1], side * ys_[i + 1]);
            if (height < -100 * (height - lowest)) continue;
            const std::optional<Top> top = top_near(i, side > 0);
            if (top && small(top->y)) found.push_back(top->x);
        }
        return found;
    }

    double value(double x) const { return value_(x); }
    double step() const { return step_; }
    double tiny() const { return tiny_; }
    const std::vector<double>& xs() const { return xs_; }
    const std::vector<double>& ys() const { return ys_; }
    const std::vector<bool>& flat() const { return flat_; }

    // Whether the function, which is as good as 0 at the values from `first` up to `last`, is not
    // between most of them: then each of them is a zero of its own, as for sin(100πx).
    bool are_separate(std::size_t first, std::size_t last) const {
        constexpr std::size_t kMostLooks = 40;
        const std::size_t every = (last - first + kMostLooks - 1) / kMostLooks;
        int looks = 0;
        int others = 0;
        for (std::size_t i = first; i + 1 < last; i += every) {
            ++looks;
            if (std::fabs(value_(xs_[i] + 0.3819 * step_)) > tiny_) ++others;  // NaN is not
        }
        return 2 * others > looks;
    }

  private:
    bool small(double y) const { return std::fabs(y) <= tiny_; }

    // 1 if value i is the highest of three, -1 if it is the lowest, 0 if it is neither.
    int top_side(std::size_t i) const {
        const double before = ys_[i - 1];
        const double here = ys_[i];
        const double after = ys_[i + 1];
        if (here >= before && here >= after && (here > before || here > after)) return 1;
        if (here <= before && here <= after && (here < before || here < after)) return -1;
        return 0;  // or one of them is no number
    }

    static void add(std::vector<double>& found, std::optional<double> x) {
        if (x) found.push_back(*x);
    }

    // As in trace(): x that is 0 except for rounding is 0.
    double tidy(double x) const { return tidy_ && std::fabs(x) < 1e-9 * step_ ? 0 : x; }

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
    bool tidy_;
    std::vector<double> xs_{};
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

bool is_empty(const Search& search) { return search.count < 3 || !(search.from < search.to); }

Function function_of(const Prepared& f, expr::AngleMode angle_mode) {
    return [&f, angle_mode](double x) { return value_of(f, angle_mode, x); };
}

Function slope_function(const Prepared* slope, expr::AngleMode angle_mode) {
    if (slope == nullptr || !slope->expression) return [](double) { return kNoValue; };
    return [slope, angle_mode](double x) { return value_of(*slope, angle_mode, x); };
}

}  // namespace

SearchedCurve searched_curve(const Prepared& f, const Prepared* slope, expr::AngleMode angle_mode,
                             const Search& search) {
    if (is_empty(search)) return {.f = &f, .slope = slope};
    return {.f = &f, .slope = slope, .values = values_of(function_of(f, angle_mode), search)};
}

std::vector<SpecialPoint> special_points(const SearchedCurve& curve, expr::AngleMode angle_mode,
                                         const Search& search) {
    if (is_empty(search)) return {};
    const Finder finder(function_of(*curve.f, angle_mode), slope_function(curve.slope, angle_mode),
                        curve.values, search);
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

namespace {

// left - right, and |left| + |right|, at x. NaN if a side has no value there.
std::pair<double, double> sides_at(const Prepared& left, const Prepared& right,
                                   expr::AngleMode angle_mode, double x) {
    const double a = value_of(left, angle_mode, x);
    const double b = value_of(right, angle_mode, x);
    return {a - b, std::fabs(a) + std::fabs(b)};
}

// Where f changes sign between a and b, which have values of opposite signs: x to the last digit,
// or where f is 0. Nothing if f has no value on the way, or if it stays far from 0 there, at a pole
// or a jump: farther than a millionth of the larger of f(a) and f(b).
std::optional<double> sign_change(const Function& f, double a, double b) {
    double ya = f(a);
    const double yb = f(b);
    // Their product would be 0 where they are smaller than 10^-162. NaN has no sign.
    if (!((ya < 0 && yb > 0) || (ya > 0 && yb < 0))) return std::nullopt;
    const double start = std::max(std::fabs(ya), std::fabs(yb));
    double y_end = yb;
    for (int k = 0; k < kHalvings; ++k) {
        const double middle = a + (b - a) / 2;
        if (middle == a || middle == b) break;
        const double y = f(middle);
        if (std::isnan(y)) return std::nullopt;
        if (y == 0) return middle;
        if ((y < 0) == (ya < 0)) {
            a = middle;
            ya = y;
        } else {
            b = middle;
            y_end = y;
        }
    }
    const bool left = std::fabs(ya) <= std::fabs(y_end);
    if (std::fabs(left ? ya : y_end) > 1e-6 * start) return std::nullopt;
    return left ? a : b;
}

// The last x with a value on the way from `inside` to `outside`, which has none. `outside` if
// `inside` has none either.
double last_value(const Function& f, double inside, double outside) {
    if (std::isnan(f(inside))) return outside;
    for (int k = 0; k < kHalvings; ++k) {
        const double middle = inside + (outside - inside) / 2;
        if (middle == inside || middle == outside) break;
        (std::isnan(f(middle)) ? outside : inside) = middle;
    }
    return inside;
}

bool is_inside(const std::vector<Piece>& pieces, double from, double to) {
    return std::ranges::any_of(
        pieces, [from, to](const Piece& piece) { return piece.from <= from && to <= piece.to; });
}

// Whether f changes by a tenth of `change`, or more, within the last digits of x: then it is only
// rounding, as ln(x) - (x - 1) + (x - 1)^2/2 is next to 1.
bool is_rounding(const Function& f, double x, double change) {
    const double y = f(x);
    const double digit = std::numeric_limits<double>::epsilon() * std::fabs(x);
    return std::ranges::any_of(std::initializer_list<double>{-3, -2, -1, 1, 2, 3}, [&](double k) {
        return std::fabs(f(x + k * digit) - y) > 0.1 * std::fabs(change);
    });
}

// A step between two values of a search can hide zeros: next to a pole, as tan(x) - x has them,
// where the zero is only 1/x away from the pole, or between two tops in one step. Then left - right
// goes up at both ends of the step but ends lower (or the other way round): the step is looked at
// 64 times as closely, at most three times, and at most `budget` times in all. Zeros found are
// added to `xs`, until there are too many. A step where the difference changes sign is left to
// Finder::zeros(): a pole there, as x/sin(x) has at π, hides no zero. If more steps need a closer
// look than `budget` allows, or a step still needs one at the closest look, `budget` ends at -1:
// then not all zeros can be found, as for sin(1/x) = 0. Steps inside a piece of `beside` are left
// to the caller: next to the pole of 1/(x - 5) = 10^12, and next to the hole of (x^2 - 1)/(x - 1) =
// 2, where rounding gives the slope any sign.
void add_hidden_zeros(const Function& relative, const Prepared& left, const Prepared& right,
                      const Prepared& slope, expr::AngleMode angle_mode,
                      const std::vector<double>& x, const std::vector<Piece>& beside,
                      const Pieces& can_have_zeros, int depth, int& budget,
                      std::vector<double>& xs) {
    constexpr int kDeepest = 3;
    constexpr std::size_t kCloser = 65;
    // The slope of smaller sides can be wrong: that of |e^x| is e^x e^x/|e^x|, and e^x e^x is too
    // small for a double where x is less than -372.
    constexpr double kSmallest = 1e-150;
    auto [last_difference, last_size] = sides_at(left, right, angle_mode, x[0]);
    double last_slope = value_of(slope, angle_mode, x[0]);
    for (std::size_t i = 0; i + 1 < x.size() && xs.size() <= kMostPoints && budget >= 0; ++i) {
        const auto [difference, size] = sides_at(left, right, angle_mode, x[i + 1]);
        const double next_slope = value_of(slope, angle_mode, x[i + 1]);
        const double change = difference - last_difference;
        const double tiny = kTiny * (size + last_size);
        const bool hidden = (last_slope > 0 && next_slope > 0 && change < -tiny) ||
                            (last_slope < 0 && next_slope < 0 && change > tiny);
        const bool crossing =
            difference != 0 && last_difference != 0 && (difference < 0) != (last_difference < 0);
        const bool too_small = size + last_size < kSmallest;
        last_difference = difference;
        last_size = size;
        last_slope = next_slope;
        if (!hidden || crossing || too_small || is_inside(beside, x[i], x[i + 1])) continue;
        // sin(x^2) - 10 goes up and down ever faster, but never comes near 0.
        if (!can_have_zeros(x[i], x[i + 1])) continue;
        const Function value = [&](double at) {
            return sides_at(left, right, angle_mode, at).first;
        };
        if (is_rounding(value, x[i], change) || is_rounding(value, x[i + 1], change)) continue;
        if (budget == 0 || depth > kDeepest) {
            budget = -1;
            return;
        }
        --budget;
        const Finder inside(relative, slope_function(&slope, angle_mode),
                            {.from = x[i], .to = x[i + 1], .count = kCloser, .y_scale = 1}, false);
        const std::vector<double> found = inside.zeros(true);
        xs.insert(xs.end(), found.begin(), found.end());
        add_hidden_zeros(relative, left, right, slope, angle_mode, inside.xs(), beside,
                         can_have_zeros, depth + 1, budget, xs);
    }
}

// The middle of the piece around x where f is 0, within `width` of x: rounding makes a function
// such as (sin(x) - 1)^2 exactly 0 on a piece around π/2 that is 2·10^-8 long. Only that piece: the
// zero of √x - 2x at 0.25 is not part of the one at 0. So each end is looked for from x: twice as
// far each time until f is not 0 there, and then between the last two.
double middle_of_zeros(const Function& f, double x, double width) {
    const auto end = [&f, x, width](double side) {
        double inside = x;
        double outside = x + side * width;
        // Not from 0, which is what is left of a width below 10^-306.
        const double least = std::max(width * 0x1p-60, std::numeric_limits<double>::denorm_min());
        for (double distance = least; distance < width; distance *= 2) {
            const double there = x + side * distance;
            if (there == x) continue;  // less than the last digit of x
            if (f(there) != 0) {       // also if there is no value
                outside = there;
                break;
            }
            inside = there;
        }
        for (int k = 0; k < kHalvings; ++k) {
            const double middle = inside + (outside - inside) / 2;
            if (middle <= std::min(inside, outside) || middle >= std::max(inside, outside)) break;
            (f(middle) == 0 ? inside : outside) = middle;
        }
        return inside;
    };
    return end(-1) / 2 + end(1) / 2;
}

// The zeros of left - right that its values at equal distances do not show: from its highest and
// lowest points between them.
// - Where it comes down to 0 without changing its sign, as 1 - sin(x) does at π/2. The relative
//   difference cannot show such a zero when a side is 0: it is 1 or -1 next to it. A lowest point
//   of |left - right| is a zero if it is 0 but for rounding: a billion times smaller than
//   |left| + |right| a little way off, a thousandth of x (or of 1). If one side is 0 there too, as
//   for (x - 1)^2 = 0, it must also be far smaller than the difference still closer to it: those of
//   e^(|x|/sin(x)) are 10^149, and 10^158 a thousandth of x away.
// - Where it goes past 0 and back between two values, as |x - 1.005| - 0.000001 does.
std::vector<double> zeros_between(const Prepared& left, const Prepared& right,
                                  const Prepared* slope, expr::AngleMode angle_mode,
                                  const Search& search, const Pieces& can_have_zeros) {
    constexpr double kTouch = 1e-9;
    const Function difference = [&left, &right, angle_mode](double x) {
        return sides_at(left, right, angle_mode, x).first;
    };
    // With y_scale 0, a top is found however small the function is.
    const Finder plain(difference, slope_function(slope, angle_mode),
                       {.from = search.from, .to = search.to, .count = search.count, .y_scale = 0},
                       false);
    const double step = plain.step();
    std::vector<double> found;
    for (const Top& top : plain.tops(can_have_zeros)) {
        if (top.maximum ? top.y > 0 : top.y < 0) {  // past 0: a zero on each side, maybe
            for (const double side : {-1.0, 1.0}) {
                const double b = top.x + side * step;
                if (const auto zero =
                        sign_change(difference, std::min(top.x, b), std::max(top.x, b))) {
                    found.push_back(*zero);
                }
            }
            continue;
        }
        const double h = 1e-3 * std::max(1.0, std::fabs(top.x));
        const double beside = std::max(sides_at(left, right, angle_mode, top.x - h).second,
                                       sides_at(left, right, angle_mode, top.x + h).second);
        if (!(std::fabs(top.y) <= kTouch * beside)) continue;  // NaN is not
        if (std::fabs(top.y) > kTouch * sides_at(left, right, angle_mode, top.x).second) {
            const double close = 1e-2 * h;
            const double around = std::fmax(std::fabs(difference(top.x - close)),
                                            std::fabs(difference(top.x + close)));
            if (std::fabs(top.y) > 1e-2 * around) continue;
        }
        found.push_back(top.y == 0 ? middle_of_zeros(difference, top.x, step) : top.x);
    }
    return found;
}

// Smaller numbers are taken to be 0 only because a double cannot hold them, as e^-x beyond 745.
constexpr double kUnderflow = 1e-250;

// The zeros in the pieces where the sides are as good as equal. A short piece is a zero where the
// difference is flat, as tan(x) - x is at 0 (it is x^3/3 there): where it changes sign, or else
// where it is nearest 0. A long piece has none: the sides only come closer and closer, as 1 -
// e^(-x) and 1 do, or both are too small for a double, as e^(-x) and 0 are beyond 745. `size` gives
// |left| + |right| at x.
std::vector<double> flat_zeros(const Finder& finder, const Function& size) {
    constexpr std::size_t kLongest = 32;
    const std::vector<double>& x = finder.xs();
    const std::vector<double>& y = finder.ys();
    const std::vector<bool>& flat = finder.flat();
    const auto real = [&size](double at) { return size(at) >= kUnderflow; };  // NaN is not
    std::vector<double> found;
    for (std::size_t i = 0; i < x.size();) {
        if (!flat[i]) {
            ++i;
            continue;
        }
        std::size_t end = i;
        while (end < x.size() && flat[end]) ++end;
        if (finder.are_separate(i, end)) {
            found.insert(found.end(), x.begin() + static_cast<std::ptrdiff_t>(i),
                         x.begin() + static_cast<std::ptrdiff_t>(end));
        } else if (end - i <= kLongest) {
            std::size_t nearest = i;
            std::optional<double> crossing;
            for (std::size_t k = i; k < end; ++k) {
                if (std::fabs(y[k]) < std::fabs(y[nearest])) nearest = k;
                if (!crossing && k + 1 < end && y[k] != 0 && y[k + 1] != 0 &&
                    (y[k] < 0) != (y[k + 1] < 0)) {
                    double a = x[k];
                    double b = x[k + 1];
                    const bool a_negative = y[k] < 0;
                    for (int halving = 0; halving < kHalvings; ++halving) {
                        const double middle = a + (b - a) / 2;
                        if (middle <= a || middle >= b) break;
                        ((finder.value(middle) < 0) == a_negative ? a : b) = middle;
                    }
                    crossing = a;
                }
            }
            double zero = y[nearest] == 0 || !crossing ? x[nearest] : *crossing;
            if (y[nearest] == 0) {  // the middle of where the sides are equal
                zero = middle_of_zeros([&finder](double at) { return finder.value(at); }, zero,
                                       static_cast<double>(end - i + 1) * finder.step());
            }
            if (real(zero) || size(zero) == 0) found.push_back(zero);
        }
        i = end;
    }
    return found;
}

}  // namespace

Zeros zeros_of(const Prepared& left, const Prepared& right, const Prepared* slope,
               expr::AngleMode angle_mode, const Search& search, const std::vector<Piece>& beside) {
    if (search.count < 3 || !(search.from < search.to)) return {};
    // The difference of the sides relative to their size, from -2 to 2; 0 where both are 0. NaN if
    // a side has no value: for 4e^x = 50e^(-0.8x), one is 0 at -900 and the other too large.
    const Function relative = [&left, &right, angle_mode](double x) {
        const double a = value_of(left, angle_mode, x);
        const double b = value_of(right, angle_mode, x);
        if (std::isnan(a) || std::isnan(b)) return kNoValue;
        const double size = std::max(std::fabs(a), std::fabs(b));
        return size == 0 ? 0 : a / size - b / size;
    };
    const Function size = [&left, &right, angle_mode](double x) {
        return sides_at(left, right, angle_mode, x).second;
    };
    const Finder finder(relative, slope_function(slope, angle_mode),
                        {.from = search.from, .to = search.to, .count = search.count, .y_scale = 1},
                        false);
    std::vector<double> xs = finder.zeros(true);
    // The Finder takes a sign change of the relative difference for a jump if it stays far from 0
    // at the last digit of x, as ln(x) - 10^-15 does near 1: there one step of x changes it by a
    // fifth. The plain difference comes as close to 0 as the digits of x allow.
    const Function plain = [&left, &right, angle_mode](double x) {
        return sides_at(left, right, angle_mode, x).first;
    };
    for (std::size_t i = 0; i + 1 < finder.xs().size(); ++i) {
        if (finder.flat()[i] || finder.flat()[i + 1]) continue;
        double a = finder.xs()[i];
        double b = finder.xs()[i + 1];
        // √(cos(x)) = 250 - x: from the end of a piece where the sides have values
        if (std::isnan(finder.ys()[i])) a = last_value(plain, b, a);
        if (std::isnan(finder.ys()[i + 1])) b = last_value(plain, a, b);
        if (const auto zero = sign_change(plain, a, b)) xs.push_back(*zero);
    }
    std::vector<double> flat = flat_zeros(finder, size);
    if (flat.size() > kMostPoints) return {.xs = std::move(flat), .too_many = true};
    xs.insert(xs.end(), flat.begin(), flat.end());
    const Pieces can_have_zeros = [&left, &right, angle_mode](double from, double to) {
        return can_be_equal(left, right, angle_mode, from, to);
    };
    for (const Top& top : finder.tops(can_have_zeros)) {
        if (std::fabs(top.y) <= finder.tiny()) xs.push_back(top.x);  // it touches 0
    }
    const std::vector<double> between =
        zeros_between(left, right, slope, angle_mode, search, can_have_zeros);
    xs.insert(xs.end(), between.begin(), between.end());
    if (slope != nullptr) {
        int budget = 1000;
        std::vector<double> hidden;
        add_hidden_zeros(relative, left, right, *slope, angle_mode, finder.xs(), beside,
                         can_have_zeros, 1, budget, hidden);
        if (budget < 0 || hidden.size() > kMostPoints) return {.too_many = true};
        xs.insert(xs.end(), hidden.begin(), hidden.end());
    }
    // Where the sides are exactly equal for a stretch, the zero is the middle of it, not the end
    // that a search came to: (sin(x) - 1)^2 + 1 and 1 are equal within 1.45 * 10^-4 of π/2, since
    // a double cannot hold 1 + 10^-16.
    for (double& x : xs) {
        if (plain(x) == 0) x = middle_of_zeros(plain, x, finder.step());
    }
    // Halving stops just short of a zero at 0, as for sin(1000x) = 0: it is 0 if the sides are
    // equal there.
    if (std::fabs(relative(0)) <= 1e-14) {  // NaN is not
        for (double& x : xs) {
            if (std::fabs(x) <= 1e-6 * finder.step()) x = 0;
        }
    }
    // A zero found twice, as a sign change and a touch, or at two places where the sides are as
    // good as equal all the way between, as (sin(x) - 1)^2 + 1 and 1 near π/2: it is where they
    // are closest.
    std::ranges::sort(xs);
    std::vector<double> kept;
    for (const double x : xs) {
        if (!kept.empty() && (x - kept.back() <= 1e-6 * finder.step() ||
                              std::fabs(relative(kept.back() / 2 + x / 2)) <= kTiny)) {
            if (std::fabs(plain(x)) < std::fabs(plain(kept.back()))) kept.back() = x;
            continue;
        }
        kept.push_back(x);
    }
    // Zeros closer than the values looked at, again and again, as those of sin(1/x) near 0: there
    // are more of them than can be found.
    std::size_t close = 0;
    for (std::size_t i = 1; i < kept.size(); ++i) {
        if (kept[i] - kept[i - 1] < finder.step() && !is_inside(beside, kept[i - 1], kept[i])) {
            ++close;
        }
    }
    if (close > 3) return {.too_many = true};
    const bool too_many = kept.size() > kMostPoints;
    return {.xs = std::move(kept), .too_many = too_many};
}

std::vector<SpecialPoint> intersections(const SearchedCurve& f, const SearchedCurve& g,
                                        expr::AngleMode angle_mode, const Search& search) {
    if (is_empty(search)) return {};
    std::vector<double> differences(search.count);
    std::ranges::transform(f.values, g.values, differences.begin(), std::minus{});
    const Function slope_f = slope_function(f.slope, angle_mode);
    const Function slope_g = slope_function(g.slope, angle_mode);
    const Finder finder(
        [&f, &g, angle_mode](double x) {
            return value_of(*f.f, angle_mode, x) - value_of(*g.f, angle_mode, x);
        },
        [&slope_f, &slope_g](double x) { return slope_f(x) - slope_g(x); }, std::move(differences),
        search);
    std::vector<double> crossings = finder.zeros(false);
    for (const double x : finder.touches()) crossings.push_back(x);
    std::vector<SpecialPoint> points;
    for (const double x : crossings) {
        const double y = value_of(*f.f, angle_mode, x);
        if (!std::isnan(y)) points.push_back({.x = x, .y = y, .kind = PointKind::Intersection});
    }
    return tidy(std::move(points), finder.step());
}

}  // namespace calc::sheet
