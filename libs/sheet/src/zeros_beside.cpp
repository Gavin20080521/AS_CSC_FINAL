#include "zeros_beside.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <iterator>
#include <limits>
#include <optional>
#include <utility>

#include "calc/sheet/bounds.hpp"
#include "calc/sheet/derivative.hpp"
#include "calc/sheet/equation.hpp"
#include "calc/sheet/near.hpp"
#include "calc/sheet/places.hpp"

namespace calc::sheet {
namespace {

// Places are looked for this far from 0, or less far if there are too many.
constexpr double kWidths[] = {
    kFarthestPlace, 1e14, 1e13, 1e12, 1e11, 1e10, 1e9, 1e8, 1e7, 1e6, 1e5, 1e4, 1000, 100, 10, 1};
// This many places, those closest to 0, are looked at closely.
constexpr std::size_t kMostClose = 12;

// On a ray, each distance is the last one divided or multiplied by the first of these factors, for
// so many steps: 12 powers of 10. Then by the next one, for 15 more. Then by 100.
struct Steps {
    double factor;
    std::size_t count;
};
constexpr Steps kFine{1.1220184543019633, 240};   // 10^0.05
constexpr Steps kCoarse{1.7782794100389228, 60};  // 10^0.25
constexpr double kFactor = 100;
// What is looked at from a place and what is looked at farther away overlap by this: a solution
// where the one ends, as 0.1 for log(x) = -1, is inside the other.
constexpr double kOverlap = 1.5;
constexpr double kClosest = 1e-307;  // smaller numbers have fewer digits
constexpr double kFarthest = 1e308;
constexpr double kNoValue = std::numeric_limits<double>::quiet_NaN();

// A step between two distances is looked at in this many parts.
constexpr int kParts = 40;
// With more zeros than this in one step or on one ray, the difference goes up and down again and
// again, as that of x sin(x) = 5000 does. Turning points, and ends of pieces where it has a value,
// are only looked at up to kMostTurns: with zeros beside some of them, there are too many.
constexpr std::size_t kMostInStep = 5;
constexpr std::size_t kMostOnRay = 20;
constexpr int kMostTurns = 20;
// The sign of the difference is not known where it can be only rounding. Up to this many values
// like that, one after the other, are skipped to find a zero between those beside them.
constexpr std::size_t kMostSkipped = 20;

// Two x that differ by less than this times x are the same.
constexpr double kSame = 1e-9;

bool same(double a, double b) {
    return std::fabs(a - b) <= kSame * std::max(std::fabs(a), std::fabs(b));
}

// A product of the two would be 0 where they are smaller than 10^-162. NaN has no sign.
bool same_sign(double a, double b) { return (a < 0 && b < 0) || (a > 0 && b > 0); }
bool opposite(double a, double b) { return same_sign(a, -b); }

// The number with the fewest digits between two others.
double simplest(double from, double to) {
    if (from <= 0 && 0 <= to) return 0;
    const double middle = from + (to - from) / 2;
    const int first = static_cast<int>(std::floor(std::log10(std::fabs(middle))));
    for (int digits = 0; digits < 17; ++digits) {
        // 10^-1 is not exactly 0.1, but 29/10 is the double next to 2.9.
        const int places = digits - first;
        const double unit = std::pow(10, std::abs(places));
        const double x =
            places > 0 ? std::round(middle * unit) / unit : std::round(middle / unit) * unit;
        if (from <= x && x <= to) return x;
    }
    return middle;
}

void add(double x, std::vector<double>& xs) {
    if (std::ranges::none_of(xs, [x](double other) { return same(x, other); })) xs.push_back(x);
}

// Whether the sides can be equal between a and b (bounds.hpp). A place such as π is not a double:
// what is found 10^-80 from it is beside the double next to it, on either side.
bool can_be_equal(const Sides& sides, expr::AngleMode angle_mode, double a, double b) {
    const double from = std::min(a, b);
    const double to = std::max(a, b);
    constexpr double kNext = 1e-15;
    return can_be_equal(sides.left, sides.right, angle_mode, from - kNext * std::fabs(from),
                        to + kNext * std::fabs(to));
}

// Whether the difference is 0 where it comes closest to 0, next to the double x. If x is next to a
// large multiple of 2π, the sides of cos(x) = 1 are almost equal there, and so are those of
// cos(x) = 1 + 1/x^2. Newton's method for the slope goes from there to the lowest point, as far as
// 30 digits can tell. Only the difference of the first two comes closer and closer to 0 on the way,
// until its sign is not known.
bool is_0_at_lowest_point(const Sides& sides, expr::AngleMode angle_mode, double x) {
    if (sides.slope == nullptr) return true;
    const auto y = [&](double distance) {
        return std::fabs(evaluate_near(sides.difference, angle_mode, x, distance, Place::Itself));
    };
    const auto slope = [&](double distance) {
        return evaluate_near(*sides.slope, angle_mode, x, distance, Place::Itself);
    };
    const auto bend = [&](double distance, double h) {
        return (slope(distance + h) - slope(distance - h)) / (2 * h);
    };
    const double farthest = 1e-11 * std::fabs(x);
    double h = farthest;
    double lowest = 0;
    double last = y(0);
    for (int step = 0; step < 100; ++step) {
        if (!is_known_near(sides.difference, angle_mode, x, lowest, Place::Itself)) return true;
        const double bent = bend(lowest, h);
        lowest -= slope(lowest) / bent;
        // There is no such point at a corner, as that of |x - 0.3|.
        if (!(std::fabs(lowest) <= farthest)) return true;
        const double there = y(lowest);
        if (there > 0.5 * last) {
            // This is the lowest point if the slope is a straight line there. If not, it has to be
            // looked at more closely: that of (1/x - 1000)^4 is not.
            if (std::fabs(bend(lowest, h / 100) / bent - 1) < 0.1) return false;
            h /= 100;
        }
        last = there;
    }
    return true;
}

// Looks at the difference of the sides on one side of a place, at distances from `start` to `end`,
// which is smaller or larger.
class Ray {
  public:
    Ray(const Sides& sides, expr::AngleMode angle_mode, double place, double side, double start,
        double end)
        : sides_(sides), angle_mode_(angle_mode), place_(place), side_(side) {
        points_.push_back(at(start));
        while (points_.back().distance != end) {
            const std::size_t steps = points_.size();
            const double factor = steps <= kFine.count                   ? kFine.factor
                                  : steps <= kFine.count + kCoarse.count ? kCoarse.factor
                                                                         : kFactor;
            const double last = points_.back().distance;
            points_.push_back(
                at(end < start ? std::max(last / factor, end) : std::min(last * factor, end)));
        }
        known_.resize(points_.size());
    }

    // Adds the zeros. Returns false if there are too many. But if the searches at equal distances
    // have looked there too (`seen`), a step with too many is left to them.
    bool add_zeros(bool seen, std::vector<double>& xs) {
        const bool touches_far_away = !turns_again_and_again_far_away();
        int turns = 0;
        std::size_t zeros = 0;
        bool at_turns = false;
        for (std::size_t i = 0; i + 1 < points_.size(); ++i) {
            std::vector<double> found;
            const double y = points_[i].y;
            const double next = points_[i + 1].y;
            if (opposite(y, next) || y == 0 || next == 0) {
                const std::optional<std::size_t> a = last_known(i);
                const std::optional<std::size_t> b = next_known(i + 1);
                if (!a || !b) continue;
                found = zeros_between(points_[*a], points_[*b]);
                i = *b - 1;
            } else if (std::isnan(y) != std::isnan(next)) {
                if (++turns <= kMostTurns) {
                    found = std::isnan(next) ? zero_before_end(points_[i], points_[i + 1])
                                             : zero_before_end(points_[i + 1], points_[i]);
                    at_turns = at_turns || !found.empty();
                }
            } else if (i > 0 && turns_around(i) && ++turns <= kMostTurns &&
                       (touches_far_away || points_[i].distance <= kFarthestPlace)) {
                found = zeros_between(points_[i - 1], points_[i + 1]);
                at_turns = at_turns || !found.empty();
            }
            if (has_too_many_) return false;
            zeros += found.size();
            const bool too_many = found.size() > kMostInStep || zeros > kMostOnRay ||
                                  (at_turns && turns > kMostTurns) || goes_up_and_down_;
            goes_up_and_down_ = false;
            if (too_many && !seen) return false;
            if (too_many) continue;
            for (const double distance : found) add(place_ + side_ * distance, xs);
        }
        return true;
    }

  private:
    struct Point {
        double distance;
        double y;  // the difference there; NaN if there is none
    };

    Point at(double distance) const {
        return {distance, evaluate_near(sides_.difference, angle_mode_, place_, side_ * distance)};
    }

    // Whether the sign of the difference is known: whether it is more than rounding.
    bool is_known(const Point& point) const {
        return is_known_near(sides_.difference, angle_mode_, place_, side_ * point.distance);
    }
    bool is_known(std::size_t i) {
        if (!known_[i]) known_[i] = is_known(points_[i]);
        return *known_[i];
    }

    // The last of points_ up to `i` where it is, or the next one from `i`.
    std::optional<std::size_t> last_known(std::size_t i) {
        for (std::size_t skipped = 0; skipped <= kMostSkipped; ++skipped, --i) {
            if (is_known(i)) return i;
            if (i == 0) break;
        }
        return std::nullopt;
    }
    std::optional<std::size_t> next_known(std::size_t i) {
        for (std::size_t skipped = 0; skipped <= kMostSkipped; ++skipped, ++i) {
            if (i == points_.size()) break;
            if (is_known(i)) return i;
        }
        return std::nullopt;
    }

    // Whether the difference is closest to 0 at points_[i], with the same sign on both sides: it
    // can touch 0 there, or cross it twice. Not if it is only a little closer, as rounding makes
    // it.
    bool turns_around(std::size_t i) {
        const double before = points_[i - 1].y;
        const double y = points_[i].y;
        const double after = points_[i + 1].y;
        return same_sign(before, after) && std::fabs(y) < std::fabs(before) &&
               std::fabs(y) < std::fabs(after) &&
               1.01 * std::fabs(y) < std::max(std::fabs(before), std::fabs(after)) &&
               is_known(i - 1) && is_known(i + 1);
    }

    // Whether the difference comes close to 0 more than a few times beyond kFarthestPlace. There,
    // 1/x^2 is nothing next to 1, not even with 30 digits: sin(x) and 1 + 1/x^2 seem to touch each
    // time. But ln(x) (80 - ln(x)) and 1600 come close only once, at e^40, and do touch.
    bool turns_again_and_again_far_away() {
        int turns = 0;
        for (std::size_t i = 1; i + 1 < points_.size() && turns <= 3; ++i) {
            if (points_[i].distance > kFarthestPlace && turns_around(i)) ++turns;
        }
        return turns > 3;
    }

    // The distances between a and b where the difference is 0.
    std::vector<double> zeros_between(const Point& a, const Point& b) {
        std::vector<Point> points{a};
        for (int i = 1; i < kParts; ++i) {
            points.push_back(at(a.distance + (b.distance - a.distance) / kParts * i));
        }
        points.push_back(b);
        std::vector<double> found;
        for (std::size_t i = 1; i < points.size() && !has_too_many_; ++i) {
            if (points[i].y == 0) {
                if (points[i - 1].y != 0) found.push_back(points[i].distance);
            } else if (const auto zero = crossing(points[i - 1], points[i])) {
                found.push_back(*zero);
            }
        }
        if (!found.empty() || !same_sign(a.y, b.y)) return found;
        // It does not cross 0 between these points: then where it is closest to 0, if it goes down
        // to 0 and does not stay far above it.
        std::size_t lowest = 1;
        for (std::size_t i = 2; i + 1 < points.size(); ++i) {
            if (std::fabs(points[i].y) < std::fabs(points[lowest].y)) lowest = i;
        }
        const double y = points[lowest].y;
        const double change =
            std::max(std::fabs(points[lowest - 1].y - y), std::fabs(points[lowest + 1].y - y));
        if (std::fabs(y) > 2 * change || sides_.slope == nullptr) return found;
        const Point low = turning_point(points[lowest - 1], points[lowest + 1]);
        if (opposite(low.y, a.y) && is_known(low)) {
            for (const Point& end : {points[lowest - 1], points[lowest + 1]}) {
                if (const auto zero = crossing(low, end)) found.push_back(*zero);
            }
        } else if (std::fabs(low.y) < 1e-3 * std::fabs(a.y) && touches_0(low)) {
            found.push_back(low.distance);
        }
        return found;
    }

    // Whether the difference is 0 at its lowest point: it is only rounding there, or almost 0 next
    // to what it is a little way off, as (1/x - 1000)^2 is at the double next to 0.001.
    bool touches_0(const Point& low) const {
        const double x = place_ + side_ * low.distance;
        const double h = 1e-12 * low.distance;
        if (!can_be_equal(sides_, angle_mode_, x - h, x + h)) return false;
        const double y = 1e3 * std::fabs(low.y);
        if (is_known(low) && !(y < std::fabs(at(low.distance * (1 - 1e-12)).y) &&
                               y < std::fabs(at(low.distance * (1 + 1e-12)).y))) {
            return false;
        }
        // Right next to the place, x has fewer digits than the distance.
        return low.distance < 1e-6 * std::fabs(x) || is_0_at_lowest_point(sides_, angle_mode_, x);
    }

    // Where the difference is 0 between `inside`, where it has a value, and the end of the piece
    // where it has one, on the way to `outside`: √(sin(4/x)) - x^2 is 0 beside each end.
    std::vector<double> zero_before_end(const Point& inside, Point outside) {
        Point end = inside;
        for (;;) {
            const Point middle = at(end.distance + (outside.distance - end.distance) / 2);
            if (middle.distance == end.distance || middle.distance == outside.distance) break;
            (std::isnan(middle.y) ? outside : end) = middle;
        }
        const auto zero = crossing(inside, end);
        return zero ? std::vector<double>{*zero} : std::vector<double>{};
    }

    // Whether the difference is small on both sides of `distance`, next to what it is a hundredth
    // of it away, and has the sign of a on one side and that of b on the other. sin(x) has not at
    // 10^29, where x has no digits left for the angle.
    bool is_change(double distance, const Point& a, const Point& b) {
        const double around = std::fmax(std::fabs(at(0.99 * distance).y),
                                        std::fabs(at(1.01 * distance).y));  // unless it is NaN
        const double step = 1e-12 * std::copysign(distance, b.distance - a.distance);
        bool others = false;
        for (int k = 1; k <= 8; ++k) {
            for (const Point* const from : {&a, &b}) {
                const Point point = at(distance + (from == &a ? -k : k) * step);
                if (std::fabs(point.y) > 0.1 * around) return false;
                others = others || (opposite(point.y, from->y) && is_known(point));
            }
        }
        // x + sin(x^2) = 10^6 has a million solutions there.
        if (others) goes_up_and_down_ = true;
        return !others;
    }

    // Where the difference changes its sign between a and b, if it does. Nothing if it stays large
    // there, as at a pole or a jump.
    std::optional<double> crossing(Point a, Point b) {
        if (!opposite(a.y, b.y)) return std::nullopt;
        const double start = std::max(std::fabs(a.y), std::fabs(b.y));
        for (;;) {
            const Point middle = at(a.distance + (b.distance - a.distance) / 2);
            if (middle.distance == a.distance || middle.distance == b.distance) break;
            if (middle.y == 0) return middle.distance;
            if (std::isnan(middle.y)) return std::nullopt;
            ((middle.y < 0) == (a.y < 0) ? a : b) = middle;
        }
        const Point& closest = std::fabs(a.y) < std::fabs(b.y) ? a : b;
        const double y = std::fabs(closest.y);
        const bool is_small = y <= 0.1 * start && (y <= 1e-6 * start || !is_known(closest));
        if (is_small && is_change(closest.distance, a, b)) return closest.distance;
        has_too_many_ = has_too_many_ || goes_through_0_again_and_again(closest.distance);
        return std::nullopt;
    }

    // Whether the difference has many zeros within 10^-9 of a distance, as that of x sin(x^3) =
    // 5000 does at 10^5: too close together to be told apart. It has no pole or gap there, so there
    // is one between two values with different signs.
    bool goes_through_0_again_and_again(double distance) const {
        constexpr int kSamples = 64;
        constexpr int kMany = 10;
        const double x = place_ + side_ * distance;
        const double h = 1e-9 * std::fabs(x);
        if (!has_no_gap(sides_.difference, angle_mode_, x - h, x + h)) return false;
        int changes = 0;
        double last = 0;
        for (int i = 0; i <= kSamples; ++i) {
            const Point point = at(distance - h + 2 * h / kSamples * i);
            if (same_sign(last, point.y) || !is_known(point)) continue;
            if (last != 0) ++changes;
            if (changes == kMany) return true;
            last = point.y;
        }
        return false;
    }

    // Where the difference turns around between a and b: where its slope changes its sign, or has
    // no value, as that of |x - 5| at 5. The values themselves would only show it to 8 digits: at
    // 10^-8 from the lowest point of 1 - sin(x), a double cannot hold the difference.
    Point turning_point(Point a, Point b) const {
        const auto slope = [this](const Point& point) {
            return evaluate_near(*sides_.slope, angle_mode_, place_, side_ * point.distance);
        };
        const bool rises = slope(a) > 0;
        for (;;) {
            const Point middle = at(a.distance + (b.distance - a.distance) / 2);
            if (middle.distance == a.distance || middle.distance == b.distance) break;
            const double there = slope(middle);
            if (there == 0 || std::isnan(there)) return middle;
            ((there > 0) == rises ? a : b) = middle;
        }
        return std::fabs(a.y) < std::fabs(b.y) ? a : b;
    }

    const Sides& sides_;
    expr::AngleMode angle_mode_;
    double place_;
    double side_;  // -1 or 1
    std::vector<Point> points_;
    std::vector<std::optional<bool>> known_;  // is_known() of each, if it was needed
    bool goes_up_and_down_ = false;           // through 0, within 10^-11 of a distance
    bool has_too_many_ = false;               // surely, wherever else has been looked
};

// How far around a place to look: ten steps of the closest search that goes that far on both sides
// of it, or up to the end of the range. Half of x where none does.
double reach(double x, const std::vector<Search>& searches, double from, double to) {
    for (const Search& search : searches) {
        const double far = 10 * (search.to - search.from) / static_cast<double>(search.count - 1);
        const bool left = search.from == from ? from <= x : search.from <= x - far;
        const bool right = search.to == to ? x <= to : x + far <= search.to;
        if (left && right) return far;
    }
    return std::fabs(x) / 2;
}

// Looks for the solutions, and keeps them.
class Finder {
  public:
    Finder(const Sides& sides, expr::AngleMode angle_mode, const Places& places,
           const std::vector<Search>& searches, double from, double to)
        : sides_(sides),
          angle_mode_(angle_mode),
          places_(places),
          searches_(searches),
          from_(from),
          to_(to),
          all_(places.close) {
        all_.insert(all_.end(), places.others.begin(), places.others.end());
        std::ranges::sort(all_);
    }

    // False from here on: there are too many solutions.

    // Beside the places.
    bool look_beside_places() {
        for (const double place : places_.close) {
            if (is_solution(place)) add(place, xs_);
            for (const double side : {-1.0, 1.0}) {
                const double start = start_beside(place, side);
                if (start > kClosest && !look(place, side, start, kClosest, false)) return false;
            }
        }
        for (const double place : places_.others) {
            if (is_solution(place)) add(place, xs_);
            look_quickly_around(place, from_, to_);
            if (xs_.size() > kMostSolutions) return false;
        }
        return true;
    }

    // Beside some of the places that are too far from 0 to be in places_. With three solutions
    // there, or beside the farthest ones that are in it, there are most likely too many, as for
    // ln(sin(x)) = -x, which has one or two in each period.
    bool look_at_some_farther_places() {
        const double width = places_.width;
        if (width == kFarthestPlace) return !go_on_beyond_places();
        const double step = 0.2 * width;
        std::ptrdiff_t seen = 0;
        for (const double far :
             {-width, width - step, -10 * width, -5 * width, 5 * width - step, 10 * width - step}) {
            if (far < from_ || far + step > to_) continue;
            if (!can_be_equal(sides_, angle_mode_, far, far + step)) continue;
            if (std::fabs(far) > width) look_quickly_between(far, far + step);
            if (count_between(xs_, far, far + step) >= kManySolutions) return false;
            seen += count_between(all_, far, far + step);
        }
        // ln(x sin(x)) = 12 only has solutions from 162755 on. One in a small piece anywhere so far
        // away is enough: there must be many.
        const double some_places = 20 * width / static_cast<double>(all_.size());
        for (const double far : {-1.37e6, 1.37e6, -1.37e9, 1.37e9, -1.37e12, 1.37e12}) {
            if (far < from_ || far + some_places > to_) continue;
            if (!can_be_equal(sides_, angle_mode_, far, far + some_places)) continue;
            look_quickly_between(far, far + some_places);
            if (count_between(xs_, far, far + some_places) > 0) return false;
        }
        // tan(1/x) has too many places around 0, not far away.
        const double next = std::max(1.0, 10 * width);
        return seen >= kManyPlaces ||
               look_where_places_are_close(std::max(from_, -next), std::min(to_, next));
    }

    // Where the solutions go on up to the last places in places_, as those of sin(x)/sin(x^2) = 0
    // do: beside the next ones, piece by piece, until there are no more solutions, or too many.
    bool look_beyond_places() {
        constexpr int kMostPieces = 20;
        constexpr int kMostHalvings = 5;
        for (const double side : {-1.0, 1.0}) {
            const double end = std::min(kFarthestPlace, side < 0 ? -from_ : to_);
            const auto count = [this, side](double near, double far) {
                return side < 0 ? count_between(xs_, -far, -near) : count_between(xs_, near, far);
            };
            double last = places_.width / 2;
            double seen = places_.width;
            for (int i = 0; seen < end && count(last, seen) > 0; ++i) {
                if (i == kMostPieces) return false;
                double next = std::min(2 * seen, end);
                if (!can_be_equal(sides_, angle_mode_, side * seen, side * next)) break;
                for (int k = 0; !look_quickly_between(side * seen, side * next); ++k) {
                    if (k == kMostHalvings) return false;
                    next = seen + (next - seen) / 2;
                }
                if (count(seen, next) >= kManySolutions) return false;
                last = seen;
                seen = next;
            }
        }
        return true;
    }

    // Away from 0: first where the searches have looked, then farther away.
    bool look_far_away() {
        for (const double side : {-1.0, 1.0}) {
            const double end = std::min(kFarthest, side < 0 ? -from_ : to_);
            double start = std::max(0.0, side < 0 ? -to_ : from_);
            if (start == 0) start = std::min(reach(0, searches_, from_, to_) / kOverlap, end);
            double seen = start;
            for (const Search& search : searches_) {
                seen = std::max(seen, side < 0 ? -search.from : search.to);
            }
            if (0 < start && start < seen) {
                look(0, side, start, std::min(kOverlap * seen, end), true);
            }
            if (0 < seen && seen < end && !look(0, side, seen, end, false)) return false;
        }
        return true;
    }

    // Whether there are three more solutions beyond places_, which goes from 10^-10 to 10^15 at
    // most: tan(log(x)) = x has some from 10^-300 to 10^300. If there is one close to either end of
    // that, looks at the next places.
    bool go_on_beyond_places() {
        struct End {
            double from, to;            // where to expect one
            double next_from, next_to;  // where to look then
        };
        for (const double side : {-1.0, 1.0}) {
            for (const End& end : {End{1e-10, 1e-4, 1e-22, 1e-10}, End{1e9, 1e15, 1e15, 1e27}}) {
                const auto count = [&](double from, double to) {
                    return count_between(xs_, std::min(side * from, side * to),
                                         std::max(side * from, side * to));
                };
                if (count(end.from, end.to) == 0) continue;
                const double from = std::min(side * end.next_from, side * end.next_to);
                const double to = std::max(side * end.next_from, side * end.next_to);
                if (from < from_ || to_ < to) continue;
                if (!look_quickly_between(from, to)) return true;
                if (count(end.next_from, end.next_to) >= kManySolutions) return true;
            }
        }
        return false;
    }

    // Those of `found` that are solutions. Nothing if there are too many.
    std::optional<std::vector<double>> solutions_among(const std::vector<double>& found) const {
        constexpr std::size_t kAll = 300;  // of more, only some are looked at
        constexpr std::size_t kSome = 100;
        if (found.size() > kAll) {
            for (std::size_t i = 0; i < kSome; ++i) {
                if (confirm(found[i * (found.size() - 1) / (kSome - 1)])) return std::nullopt;
            }
            return std::vector<double>{};
        }
        std::vector<double> solutions;
        for (const double x : found) {
            if (confirm(x)) solutions.push_back(x);
            if (solutions.size() > kMostSolutions) return std::nullopt;
        }
        return solutions;
    }

    // What the searches have found.
    void add_found(const std::vector<double>& found) {
        for (const double x : found) {
            if (is_beside_place(x, kFarthest)) {
                // Mostly it was found from the place too, but two zeros close together can be in
                // one step of a ray.
                const double place = closest_place(x);
                const double distance = std::fabs(x - place);
                if (distance == 0) continue;
                look(place, x < place ? -1 : 1, 1.001 * distance, 0.999 * distance, true);
                // Next to the place it is only rounding, and so it is if it is not known that the
                // sides differ a little way off, as for (1 - cos(x))/x^2 = 1/2.
                const Blur blur = blur_around(x);
                if ((blur.before <= place && place <= blur.after) || !value_at(blur.before).known ||
                    !value_at(blur.after).known) {
                    continue;
                }
            }
            if (const auto zero = confirm(x)) add(*zero, xs_);
        }
    }

    // Beyond the searches, with the step of the widest one, if that has solutions in its outer
    // half. Twice as far each time, until there are none: 5000 cos(√x) = x has its last one at
    // 4818, and √(cos(x)) tan(√x) = 12.5 has no last one.
    bool look_beyond_searches() {
        if (searches_.empty()) return true;
        const Search& widest = searches_.back();
        const double step = (widest.to - widest.from) / static_cast<double>(widest.count - 1);
        for (const double side : {-1.0, 1.0}) {
            const double end = side < 0 ? -from_ : to_;
            const double first = side < 0 ? -widest.from : widest.to;
            int poles = 0;
            for (double seen = first; 0 < seen && seen < end; seen *= 2) {
                const double inner = side * seen / 2;
                const double outer = side * seen;
                const auto here =
                    count_between(xs_, std::min(inner, outer), std::max(inner, outer));
                if (here == 0 || poles > kMostPoles) break;
                if (seen > 64 * first || xs_.size() > kMostSolutions) return false;
                poles += look_with_steps(side, seen, std::min(2 * seen, end), step);
            }
        }
        return true;
    }

    // Beside each solution: where there is one, there can be more, less than a step of a search
    // away, as for x/100 - cos(1.5x) = 230. Those that are found are looked at too.
    bool look_beside_solutions() {
        const double widest_search = searches_.empty() ? 0 : searches_.back().to;
        for (std::size_t i = 0; i < xs_.size(); ++i) {
            if (xs_.size() > kMostSolutions) return false;
            const double x = xs_[i];
            const double start = 0.3 * reach(x, searches_, from_, to_);
            if (std::fabs(x) > places_.width && std::fabs(x) < widest_search) {
                look_quickly_between(std::max(x - start, from_), std::min(x + start, to_));
            }
            for (const double side : {-1.0, 1.0}) {
                // The last two distances, and the differences there
                double before = 0;
                double before_y = kNoValue;
                double last = 0;
                double last_y = kNoValue;
                const double closest = std::max(1e-6 * start, kClosest);
                for (double distance = start; distance > closest; distance /= kFine.factor) {
                    const double there = x + side * distance;
                    const double y = from_ <= there && there <= to_ ? plain(there) : kNoValue;
                    // Where it is much closer to 0 in the middle, it can touch 0: cos(x^(-4)) = 1.
                    // Closer to x, the values differ only by rounding.
                    const bool turns = distance > 1e-3 * start && same_sign(before_y, last_y) &&
                                       same_sign(last_y, y) &&
                                       2 * std::fabs(last_y) < std::fabs(before_y) &&
                                       2 * std::fabs(last_y) < std::fabs(y);
                    if (opposite(last_y, y) || (turns && ++turns_ <= kMostTurnsLookedAt)) {
                        std::vector<double> zeros;
                        const double from = turns ? before : last;
                        if (!Ray(sides_, angle_mode_, x, side, from, distance)
                                 .add_zeros(true, zeros)) {
                            return false;
                        }
                        for (const double zero : zeros) {
                            if (!is_new(zero)) continue;
                            if (const auto known = confirm(zero)) add(*known, xs_);
                        }
                    }
                    before = last;
                    before_y = last_y;
                    last = distance;
                    last_y = y;
                }
            }
        }
        return true;
    }

    // Whether the solutions come at about the same distances up to where a part of the equation is
    // too large for a double, as those of e^(x^2) sin(x) = 1 do up to 26: then there are most
    // likely more beyond.
    bool go_on_to_overflow() const {
        constexpr std::size_t kInRow = 5;
        std::vector<double> xs = xs_;
        for (const double side : {-1.0, 1.0}) {
            std::ranges::sort(xs, {}, [side](double x) { return -side * x; });  // from outside
            if (xs.size() < kInRow) return false;
            const double gap = std::fabs(xs[0] - xs[1]);
            bool alike = true;
            for (std::size_t i = 2; i < kInRow; ++i) {
                const double other = std::fabs(xs[i - 1] - xs[i]);
                alike = alike && gap < 2 * other && other < 2 * gap;
            }
            for (const double steps : {1.0, 1.5, 2.0}) {
                const double next = xs[0] + side * steps * gap;
                if (alike && from_ <= next && next <= to_ &&
                    is_too_large(sides_.difference, angle_mode_, next)) {
                    return true;
                }
            }
        }
        return false;
    }

    // Whether there were too many somewhere, though the search went on; or most likely are, beside
    // ends that it has not looked at.
    bool has_too_many() const {
        return has_too_many_ || (ends_ > kMostEnds && ends_with_zero_ >= kManySolutions);
    }

    std::vector<double> solutions() {
        std::erase_if(xs_, [this](double x) { return is_only_too_small(x); });
        std::ranges::sort(xs_);
        // Those that are one solution, because it is not known that the sides differ between them
        std::vector<double> kept;
        for (std::size_t i = 0; i < xs_.size();) {
            std::vector<double> same{xs_[i]};
            Blur blur = blur_around(xs_[i]);
            for (++i; i < xs_.size(); ++i) {
                const Blur next = blur_around(xs_[i]);
                if (next.is_sharp() || (blur.to < xs_[i] && same.back() < next.from)) break;
                same.push_back(xs_[i]);
                blur = {.from = std::min(blur.from, next.from),
                        .to = std::max(blur.to, next.to),
                        .before = std::min(blur.before, next.before),
                        .after = std::max(blur.after, next.after)};
            }
            add(blur.is_sharp() ? same.front() : meant(same, blur), kept);
        }
        return kept;
    }
    // Those of solutions() that are only the digits that are known.
    const std::vector<double>& rounded() const { return rounded_; }

  private:
    // With so many solutions beside so many places, there are most likely many more.
    static constexpr std::ptrdiff_t kManySolutions = 3;
    static constexpr std::ptrdiff_t kManyPlaces = 10;
    // look_beyond_searches() stops with more poles than this, as tan(x) has.
    static constexpr int kMostPoles = 200;
    // look_quickly() looks at so many ends of pieces where the difference has a value, and
    // look_beside_solutions() at so many turning points.
    static constexpr int kMostEnds = 100;
    static constexpr int kMostTurnsLookedAt = 200;

    static std::ptrdiff_t count_between(const std::vector<double>& xs, double from, double to) {
        return std::ranges::count_if(xs, [from, to](double x) { return from <= x && x <= to; });
    }

    // There are too many places between `from` and `to`, as those of tan(1/(x - 2)), which come
    // closer and closer together next to 2. Cuts that in half again and again, until a half has
    // some of them, but not too many, and looks beside those.
    bool look_where_places_are_close(double from, double to) {
        constexpr std::size_t kMostPieces = 100;
        constexpr int kMostLooks = 6;
        std::vector<Piece> pieces{{.from = from, .to = to}};  // with too many
        int looks = 0;
        for (std::size_t i = 0; i < std::min(pieces.size(), kMostPieces); ++i) {
            const Piece piece = pieces[i];
            const double middle = piece.from + (piece.to - piece.from) / 2;
            for (const Piece& half :
                 {Piece{.from = piece.from, .to = middle}, Piece{.from = middle, .to = piece.to}}) {
                if (!can_be_equal(sides_, angle_mode_, half.from, half.to)) continue;
                const auto places =
                    special_places(sides_.difference, angle_mode_, half.from, half.to);
                if (!places) {
                    pieces.push_back(half);
                    continue;
                }
                if (std::ssize(*places) < kManyPlaces) continue;
                const double first = places->front();
                const double last = (*places)[kManyPlaces - 1];
                look_quickly_between(first, last);
                if (count_between(xs_, first, last) >= kManySolutions) return false;
                if (++looks == kMostLooks) return true;
            }
        }
        return true;
    }

    // Returns false if there are too many.
    bool look(double place, double side, double start, double end, bool seen) {
        if (!can_be_equal(sides_, angle_mode_, place + side * start, place + side * end)) {
            return true;
        }
        std::vector<double> zeros;
        if (!Ray(sides_, angle_mode_, place, side, start, end).add_zeros(seen, zeros)) {
            has_too_many_ = true;
            return false;
        }
        for (const double x : zeros) {
            if (!is_beside_place(x, std::fabs(x - place))) add_zero(x);
        }
        return true;
    }

    bool is_new(double x) const {
        return std::ranges::none_of(xs_, [x](double other) { return same(x, other); });
    }

    // Adds what a ray has found. Far from a place, that can be only rounding.
    void add_zero(double x) {
        const std::optional<double> zero = is_far(x) ? confirm(x) : x;
        if (zero) add(*zero, xs_);
    }
    bool is_far(double x) const { return std::fabs(x - closest_place(x)) > 1e-3 * std::fabs(x); }

    // Between two distances from 0, with 16 digits, at equal distances. Returns the number of
    // changes of sign that are no solutions.
    int look_with_steps(double side, double start, double end, double step) {
        const auto value = [this](double x) { return plain(x); };
        int others = 0;
        double last = side * start;
        double last_y = plain(last);
        for (int i = 1; side * last < end; ++i) {
            const double x = side * std::min(start + i * step, end);
            const double y = plain(x);
            if (opposite(last_y, y)) {
                const auto change = change_of_sign(value, last, x);
                const double low = 1e-3 * std::min(std::fabs(last_y), std::fabs(y));
                const auto zero =
                    change && std::fabs(plain(*change)) < low ? confirm(*change) : std::nullopt;
                if (zero) {
                    add(*zero, xs_);
                } else if (++others > kMostPoles) {
                    break;
                }
            }
            last = x;
            last_y = y;
        }
        return others;
    }

    // The same for places that are not in places_, if there are not too many: then it returns
    // false. Only where it has not looked yet.
    bool look_quickly_between(double a, double b) {
        double from = std::min(a, b);
        double to = std::max(a, b);
        for (const Piece& seen : seen_) {
            if (seen.from <= from && from < seen.to) from = seen.to;
            if (seen.from < to && to <= seen.to) to = seen.from;
        }
        if (!(from < to)) return true;
        const auto places = special_places(sides_.difference, angle_mode_, from, to);
        if (!places) return false;
        seen_.push_back({.from = from, .to = to});
        for (const double place : *places) {
            const auto after = std::ranges::lower_bound(all_, place);
            if (after == all_.end() || *after != place) all_.insert(after, place);
        }
        for (const double place : *places) {
            if (is_solution(place)) add(place, xs_);
            look_quickly_around(place, from, to);  // the places outside are not known
        }
        return true;
    }

    // Both sides of a place, between `from` and `to`, with larger steps and 16 digits. Only where
    // the sign changes, and next to the place, all digits are used.
    void look_quickly_around(double place, double from, double to) {
        look_quickly(place, -1, std::min(start_beside(place, -1), place - from));
        look_quickly(place, 1, std::min(start_beside(place, 1), to - place));
    }
    void look_quickly(double place, double side, double start) {
        if (!can_be_equal(sides_, angle_mode_, place, place + side * start)) return;
        constexpr double kStep = 3.1622776601683795;  // 10^0.5
        double last = start;
        double last_y = plain(place + side * start);
        // Where the difference begins or ends to have a value, too: 3^tan(x) = x^100 has solutions
        // a little farther from the poles of tan(x) than where 3^tan(x) is too large for a double.
        double before = start;
        double before_y = last_y;
        const auto next = [&](double distance, double y) {
            const bool is_end = std::isnan(before_y) != std::isnan(y) && ++ends_ <= kMostEnds;
            if (opposite(last_y, y)) {
                look(place, side, last, distance, true);
            } else if (is_end) {
                const std::size_t known = xs_.size();
                look(place, side, before, distance, true);
                if (xs_.size() > known) ++ends_with_zero_;
            }
            before = distance;
            before_y = y;
            if (y == 0 || std::isnan(y)) return;
            last = distance;
            last_y = y;
        };
        const double size = std::max(1.0, std::fabs(place));
        double distance = start / kStep;
        for (; distance > 1e-8 * size; distance /= kStep) {
            next(distance, plain(place + side * distance));
        }
        for (const double close : {1e-9, 1e-12, 1e-16, 1e-22, 1e-30, 1e-60, 1e-150, 1e-300}) {
            if (close * size < last) {
                next(close * size,
                     evaluate_near(sides_.difference, angle_mode_, place, side * close * size));
            }
        }
    }

    double plain(double x) const {
        return evaluate(sides_.difference, angle_mode_, x).value_or(kNoValue);
    }

    // The difference at x with all its digits, and whether that is more than rounding.
    struct Value {
        double y = kNoValue;
        bool known = false;
    };
    Value value_at(double x) const { return value_at(sides_.difference, x); }
    Value value_at(const Prepared& f, double x) const {
        const double place = closest_place(x);
        const auto from = [&](double there, Place kind) {
            return Value{.y = evaluate_near(f, angle_mode_, there, x - there, kind),
                         .known = is_known_near(f, angle_mode_, there, x - there, kind)};
        };
        const Value value = from(place, Place::Meant);
        if (value.known || std::isnan(value.y)) return value;
        // The values at the place can be so much larger that the digits here are lost, and the
        // sine of a large change has only 16. Then x itself is better. But next to √2, x is not
        // the number that is meant.
        if (std::fabs(x - place) <= 1e-6 * std::fabs(x)) return value;
        const Value itself = from(x, Place::Itself);
        return std::isnan(itself.y) ? value : itself;
    }

    // Around a solution, where it is not known whether the sides differ, because they are almost
    // equal there: ln(x) and (x - 1) - (x - 1)^2/2 are from 0.99999 to 1.00001.
    struct Blur {
        double from = 0;
        double to = 0;
        double before = 0;  // a little way off, where it is known, or where there is no value
        double after = 0;
        bool is_sharp() const { return from == to; }  // the solution has all its digits
    };
    Blur blur_around(double x) const {
        constexpr double kFirst = 1e-11;
        const double size = x == 0 ? 1 : std::max(std::fabs(x), kClosest / kFirst);
        Blur blur{.from = x, .to = x, .before = x, .after = x};
        for (const double side : {-1.0, 1.0}) {
            for (double distance = kFirst * size; distance < 0.5 * size; distance *= 3) {
                const double there = x + side * distance;
                (side < 0 ? blur.before : blur.after) = there;
                const Value value = value_at(there);
                if (value.known || std::isnan(value.y)) break;
                (side < 0 ? blur.from : blur.to) = there;
            }
        }
        return blur;
    }

    // Whether the difference is 0 at x, a little way from `before` and `after`: it changes its sign
    // there, or almost touches 0, or begins or ends to have a value.
    bool is_zero(double before, double x, double after) const {
        const double y_before = value_at(before).y;
        const double y_after = value_at(after).y;
        if (!same_sign(y_before, y_after)) return true;
        const double y = 1e3 * std::fabs(value_at(x).y);
        return y < std::fabs(y_before) && y < std::fabs(y_after) &&
               is_0_at_lowest_point(sides_, angle_mode_, x);
    }
    bool is_zero(double x) const {
        const Blur blur = blur_around(x);
        if (blur.is_sharp()) return is_zero(blur.before, x, blur.after);
        // Not if the sides stay the same with 16 digits from there on, as 2^x + 1 and 2^x do.
        if (!is_end(blur.before) || !is_end(blur.after)) return false;
        const double place = closest_place(x);
        return !has_lost_angle(sides_.difference, angle_mode_, place, x - place);
    }
    // Whether it is known at x that the sides differ, or that one has no value.
    bool is_end(double x) const {
        const Value value = value_at(x);
        return value.known || std::isnan(value.y);
    }

    // x, if it is a solution. With 16 digits, 1/x = 1 - (x - 1) + (x - 1)^2 also seems to have some
    // within 0.00001 of 1; but with 30 digits, the sides differ there. Then the solution that is
    // meant, if there is one where 16 digits cannot tell.
    std::optional<double> confirm(double x) const {
        if (std::ranges::binary_search(all_, x)) {
            return is_solution(x) ? std::optional(x) : std::nullopt;
        }
        // Not where the sides jump over each other between two doubles, as 1/sin(e^x) and 0.5 do
        // at 66.
        if (!can_be_equal(sides_, angle_mode_, x, x)) return std::nullopt;
        if (is_zero(x)) return x;
        constexpr double kDigits = 1e-13;
        const auto size = [&](double at) {
            const auto left = evaluate(sides_.left, angle_mode_, at);
            const auto right = evaluate(sides_.right, angle_mode_, at);
            return left && right ? std::fabs(*left) + std::fabs(*right) : kNoValue;
        };
        // Up to where the difference is more than what x can be wrong by. From a place, as x^x
        // is known from 0, it can have fewer digits than at x itself.
        const double place = closest_place(x);
        const auto end = [&](double side) {
            double there = x;
            for (double distance = 1e-11; distance < 0.5; distance *= 3) {
                there = x + side * distance * std::fabs(x);
                if (!(std::fabs(value_at(there).y) < kDigits * size(there)) &&
                    is_known_near(sides_.difference, angle_mode_, place, there - place)) {
                    break;
                }
            }
            return there;
        };
        const double a = end(-1);
        const double b = end(1);
        const auto zero = opposite(value_at(a).y, value_at(b).y)
                              ? change_of_sign([this](double at) { return value_at(at).y; }, a, b)
                              : zero_of_derivative(a, b);
        return zero && is_zero(*zero) ? zero : std::nullopt;
    }

    // Which number is meant by solutions that are only one. The difference of ln(x) and (x - 1) -
    // (x - 1)^2/2 is 0 at 1, and so are its first two derivatives. So the second one goes through 0
    // there, and that can be seen to the last digit. If no derivative shows it, only the digits
    // that are known.
    double meant(const std::vector<double>& same, const Blur& blur) {
        for (const double x : same) {
            if (std::ranges::binary_search(all_, x) && is_solution(x)) return x;
        }
        const auto zero = zero_of_derivative(blur.before, blur.after);
        if (zero && !value_at(*zero).known) return *zero;
        const double x = same[same.size() / 2];
        if (blur.after - blur.before < 1e-9 * std::fabs(x)) return x;
        // Nothing is known around it if a number in the formula is not known: sin(e^100).
        if (!is_end(blur.before) || !is_end(blur.after)) return x;
        const double known = simplest(blur.before, blur.after);
        if (std::trunc(known) != known) rounded_.push_back(known);
        return known;
    }

    // Where the first derivative of the difference that goes through 0 between a and b does so, if
    // that is known to the last digit.
    std::optional<double> zero_of_derivative(double a, double b) const {
        constexpr int kMostDerivatives = 6;
        ExpressionPtr expression = sides_.difference.expression;
        for (int i = 0; i < kMostDerivatives; ++i) {
            const std::optional<ExpressionPtr> found = derivative(expression, angle_mode_);
            if (!found) break;
            expression = *found;
            const Prepared slope = measure(expression);
            if (slope.steps > kMaxSteps || slope.depth > kMaxDepth) break;
            const auto value = [&](double x) {
                return evaluate(slope, angle_mode_, x).value_or(kNoValue);
            };
            const auto zero = change_of_sign(value, a, b);
            if (!zero) continue;
            const double before = *zero - 3e-11 * std::fabs(*zero);
            const double after = *zero + 3e-11 * std::fabs(*zero);
            const Value y_before = value_at(slope, before);
            const Value y_after = value_at(slope, after);
            if (y_before.known && y_after.known && opposite(y_before.y, y_after.y)) return zero;
        }
        return std::nullopt;
    }
    static std::optional<double> change_of_sign(const std::function<double(double)>& value,
                                                double a, double b) {
        const double start = value(a);
        if (!opposite(start, value(b))) return std::nullopt;
        for (;;) {
            const double middle = a + (b - a) / 2;
            if (middle == a || middle == b) return a;
            const double y = value(middle);
            if (y == 0) return middle;
            if (std::isnan(y)) return std::nullopt;
            (same_sign(y, start) ? a : b) = middle;
        }
    }

    // How far from a place to look at first: not past the next place.
    double start_beside(double place, double side) const {
        double start = std::min(kOverlap * reach(place, searches_, from_, to_),
                                side < 0 ? place - from_ : to_ - place);
        const auto here = std::ranges::lower_bound(all_, place);
        if (side < 0 && here != all_.begin()) {
            start = std::min(start, 0.75 * (place - *std::prev(here)));
        }
        if (side > 0 && std::next(here) != all_.end()) {
            start = std::min(start, 0.75 * (*std::next(here) - place));
        }
        return start;
    }

    double closest_place(double x) const {
        const auto after = std::ranges::lower_bound(all_, x);
        if (after == all_.end()) return all_.back();
        if (after == all_.begin()) return all_.front();
        return x - *std::prev(after) < *after - x ? *std::prev(after) : *after;
    }

    // Whether x is so close to a place, and closer than `distance`, that what is found from there
    // counts: from any other place, x has fewer digits.
    bool is_beside_place(double x, double distance) const {
        const double place = closest_place(x);
        const double here = std::fabs(x - place);
        return here < distance && here <= reach(place, searches_, from_, to_);
    }

    // Whether a place is a solution. Not if it is not known whether the sides differ around it:
    // then they are only too small for a double, as e^(-x) is at 1000. But if they have no value
    // around it, it is the only x where they have, as 10 for √(x - 10) + √(10 - x) = 0.
    bool is_solution(double place) const {
        const auto size = [&](const Prepared& f) {
            return std::fabs(evaluate_near(f, angle_mode_, place, 0));
        };
        // 0, but for the last of 30 digits. tan(x) - e^x at -1000π is -10^-1364, which becomes the
        // smallest double.
        const double zero = std::max(1e-28 * (size(sides_.left) + size(sides_.right)),
                                     std::numeric_limits<double>::denorm_min());
        const double here = evaluate_near(sides_.difference, angle_mode_, place, 0);
        if (!(std::fabs(here) <= zero) && !is_only_rounding(place)) {
            // The solution of e^(2x) = tan(x) next to -360 degrees is 10^-311 from it.
            constexpr double kNext = 2 * kClosest;
            return std::fabs(here) < 10 * kClosest &&
                   opposite(evaluate_near(sides_.difference, angle_mode_, place, -kNext),
                            evaluate_near(sides_.difference, angle_mode_, place, kNext));
        }
        // The sign of what is too small for a double is known: -sin(x)^2 - e^(-x) is less than 0 on
        // both sides of 1000π and there too, so that is no solution.
        const double sign = std::fabs(here) == std::numeric_limits<double>::denorm_min() ? here : 0;
        const auto beside = [&](double distance) {
            return Value{.y = evaluate_near(sides_.difference, angle_mode_, place, distance),
                         .known = is_known_near(sides_.difference, angle_mode_, place, distance)};
        };
        bool alone = true;
        for (const double distance : {1e-6, 1e-4, 1e-2, 0.1}) {
            const double h = distance * std::max(1.0, std::fabs(place));
            const Value before = beside(-h);
            const Value after = beside(h);
            if (before.known && after.known) {
                return !(before.y * sign > 0 && after.y * sign > 0);
            }
            if (before.known || after.known) return true;
            alone = alone && std::isnan(before.y) && std::isnan(after.y);
        }
        return alone;
    }

    // Whether the difference is only rounding at a place, next to what it is a little way off:
    // ln(√2· √2/2) - x is, at 0.
    bool is_only_rounding(double place) const {
        const double h = 1e-13 * (place == 0 ? 1 : std::fabs(place));
        const Value here = value_at(place);
        const Value before = value_at(place - h);
        const Value after = value_at(place + h);
        const double y = 10 * std::fabs(here.y);
        return !here.known && before.known && after.known && y < std::fabs(before.y) &&
               y < std::fabs(after.y);
    }

    // Whether x only looks like a solution because a part of the sides is too small for a double
    // there: e^(-x) and 0 beyond 745, or e^(-x)/e^(-x - 1) and 1 at 744, where both powers are the
    // smallest double. Or because that begins there: x^4/10^x is 10^-299 at 308, and nothing from
    // 308.3 on, where 10^x is too large. Then it is no solution with other numbers for those parts.
    // But e^(-x) (x - 740) changes its sign at 740, whatever e^(-740) is.
    bool is_only_too_small(double x) const {
        const double place = closest_place(x);
        const auto is_too_small = [&](double at) {
            return is_too_small_near(sides_.difference, angle_mode_, place, at - place);
        };
        // Right next to x: from its solution at 2.5·10^9, e^(700000x - 0.00028x^2) = 9.18·10^34
        // has only 0.001 to go to where the left side is too large for a double.
        constexpr double kNext = 1e-15;
        if (!is_too_small(x) && !is_too_small(x - kNext * std::fabs(x)) &&
            !is_too_small(x + kNext * std::fabs(x))) {
            return false;
        }
        for (const std::uint32_t seed : {1u, 2u, 3u}) {
            const auto value = [&](double at) {
                return evaluate_with_others(sides_.difference, angle_mode_, place, at - place,
                                            seed);
            };
            const double here = std::fabs(value(x));
            // A little way off, but not so far that there is no value any more
            double before = kNoValue;
            double after = kNoValue;
            for (double part = 1e-7; part > 1e-14; part /= 100) {
                before = value(x - part * std::fabs(x));
                after = value(x + part * std::fabs(x));
                if (!std::isnan(before) && !std::isnan(after)) break;
            }
            const bool touches = 1e3 * here < std::fabs(before) && 1e3 * here < std::fabs(after);
            if (here != 0 && !touches && !opposite(before, after)) return true;
        }
        return false;
    }

    const Sides& sides_;
    expr::AngleMode angle_mode_;
    const Places& places_;
    const std::vector<Search>& searches_;
    double from_;
    double to_;
    std::vector<double> all_;  // the places, sorted
    std::vector<Piece> seen_;  // by look_quickly_between()
    int ends_ = 0;             // that look_quickly() has come to
    int ends_with_zero_ = 0;   // those that have a solution beside them
    int turns_ = 0;            // that look_beside_solutions() has come to
    bool has_too_many_ = false;
    std::vector<double> xs_;
    std::vector<double> rounded_;
};

}  // namespace

Places places_to_look_at(const Prepared& difference, expr::AngleMode angle_mode, double from,
                         double to) {
    Places places;
    std::vector<double> all;
    for (const double width : kWidths) {
        const double first = std::max(from, -width);
        const double last = std::min(to, width);
        const auto found = first < last ? special_places(difference, angle_mode, first, last)
                                        : std::vector<double>{};
        if (!found) continue;
        all = *found;
        places.width = width;
        break;
    }
    std::erase(all, 0);
    std::ranges::sort(all, {}, [](double x) { return std::fabs(x); });
    const auto rest = all.begin() + static_cast<std::ptrdiff_t>(std::min(all.size(), kMostClose));
    places.close = {all.begin(), rest};
    places.others = {rest, all.end()};
    for (const double place : {from, 0.0, to}) {
        if (std::isfinite(place) && from <= place && place <= to) {
            std::erase(places.others, place);
            places.close.push_back(place);
        }
    }
    std::ranges::sort(places.close);
    const auto repeated = std::ranges::unique(places.close);
    places.close.erase(repeated.begin(), repeated.end());
    return places;
}

std::vector<Piece> pieces_beside(const Places& places, const std::vector<Search>& searches,
                                 double from, double to) {
    std::vector<Piece> pieces;
    for (const std::vector<double>* const some : {&places.close, &places.others}) {
        for (const double place : *some) {
            const double far = reach(place, searches, from, to);
            pieces.push_back({.from = place - far, .to = place + far});
        }
    }
    return pieces;
}

std::optional<std::vector<double>> solutions_among(const std::vector<double>& found,
                                                   const Sides& sides, expr::AngleMode angle_mode,
                                                   const Places& places,
                                                   const std::vector<Search>& searches, double from,
                                                   double to) {
    return Finder(sides, angle_mode, places, searches, from, to).solutions_among(found);
}

Zeros with_zeros_beside(const std::vector<double>& found, const Sides& sides,
                        expr::AngleMode angle_mode, const Places& places,
                        const std::vector<Search>& searches, double from, double to) {
    Finder finder(sides, angle_mode, places, searches, from, to);
    if (!finder.look_beside_places() || !finder.look_beyond_places() ||
        !finder.look_at_some_farther_places() || !finder.look_far_away()) {
        return {.too_many = true};
    }
    finder.add_found(found);
    if (finder.has_too_many() || !finder.look_beyond_searches() ||
        !finder.look_beside_solutions() || finder.has_too_many() || finder.go_on_to_overflow()) {
        return {.too_many = true};
    }
    const std::vector<double> xs = finder.solutions();
    return {.xs = xs, .rounded = finder.rounded()};
}

}  // namespace calc::sheet
