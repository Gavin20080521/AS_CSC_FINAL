#include "identity.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <optional>
#include <vector>

#include "calc/sheet/near.hpp"

namespace calc::sheet {
namespace {

// With more places than this, the sides are only compared with 30 digits between those where they
// are the same with 16.
constexpr std::size_t kMostCompared = 40;

// Two sides that differ by more than this part of their size clearly do. ln(cos(x) + e^x) and x do
// not from 26 on, though they are never the same along a piece.
constexpr double kClearly = 1e-6;

// Some x between two places, or between one and ∞; none of them special.
std::vector<double> some_between(double from, double to) {
    std::vector<double> xs;
    if (std::isfinite(from) && std::isfinite(to)) {
        for (const double part : {0.3819, 0.7431, 0.0517, 0.9371, 0.0031, 0.9973}) {
            xs.push_back(from + part * (to - from));
        }
    }
    // Also very close to a place, where 1 + e^(-10^5 (x - 5)^2) differs from 1.
    for (const double part : {0.3819, 0.8731, 1.0931, 1.7931, 5.317, 47.11, 0.0137, 1234.5, 98765.4,
                              1e-4, 1e-7, 1e-10}) {
        if (std::isfinite(from)) xs.push_back(from + part * std::max(1.0, std::fabs(from)));
        if (std::isfinite(to)) xs.push_back(to - part * std::max(1.0, std::fabs(to)));
    }
    std::erase_if(xs, [from, to](double x) { return !(from < x && x < to); });
    return xs;
}

class Comparison {
  public:
    Comparison(const Sides& sides, expr::AngleMode angle_mode)
        : sides_(sides), angle_mode_(angle_mode) {}

    // Whether the sides are equal all the way between two places; nothing if that is not known.
    std::optional<bool> are_equal(double from, double to) const {
        constexpr int kEnough = 3;
        int equal = 0;
        int perhaps = 0;         // where nothing is known of an angle: cos(x^100) could be 1 at 5
        int with_16_digits = 0;  // sin(e^100) is not known at all with 30: it could be anything
        for (const double x : some_between(from, to)) {
            const std::optional<bool> zero = is_zero_at(sides_.difference, angle_mode_, x);
            if (!zero) continue;  // no value there
            if (!*zero) return false;
            ++(has_lost_angle(sides_.difference, angle_mode_, x, 0) ? perhaps : equal);
            if (look_equal(x)) ++with_16_digits;
        }
        if (equal == 0) equal = perhaps;
        if (equal >= kEnough && with_16_digits >= kEnough) return true;
        return std::nullopt;
    }

    // Whether they can be, with 16 digits: a quick look.
    bool can_be_equal(double from, double to) const {
        const std::vector<double> xs = some_between(from, to);
        return std::ranges::any_of(xs, [this](double x) { return look_equal(x); });
    }

    // Whether they clearly differ somewhere between two places.
    bool clearly_differ(double from, double to) const {
        const std::vector<double> xs = some_between(from, to);
        return std::ranges::any_of(xs, [this](double x) { return apart(x) > kClearly; });
    }

    // Whether the sides are equal at x, as far as 30 digits can tell.
    bool seem_equal(double x) const {
        return is_zero_at(sides_.difference, angle_mode_, x) == std::optional(true);
    }

  private:
    bool look_equal(double x) const { return apart(x) <= 1e-9; }

    // How far apart the sides are at x, as a part of their size. NaN if one has no value.
    double apart(double x) const {
        const auto a = evaluate(sides_.left, angle_mode_, x);
        const auto b = evaluate(sides_.right, angle_mode_, x);
        if (!a || !b) return std::numeric_limits<double>::quiet_NaN();
        return *a == *b ? 0 : std::fabs(*a - *b) / std::max(std::fabs(*a), std::fabs(*b));
    }

    const Sides& sides_;
    expr::AngleMode angle_mode_;
};

}  // namespace

Truth truth_of(const Sides& sides, expr::AngleMode angle_mode, const Places& places, double from,
               double to) {
    constexpr double kInfinity = std::numeric_limits<double>::infinity();
    std::vector<double> ends = places.close;
    ends.insert(ends.end(), places.others.begin(), places.others.end());
    // Farther away than places.width there are more places, which are not known.
    const bool all_known = places.width >= kFarthestPlace;
    ends.push_back(std::max(from, all_known ? -kInfinity : -places.width));
    ends.push_back(std::min(to, all_known ? kInfinity : places.width));
    std::ranges::sort(ends);

    const Comparison comparison(sides, angle_mode);
    // One piece or more, one after the other, where the sides are equal
    struct Stretch {
        double from;
        double to;
        bool after_different;  // there are pieces before it where they are not
        bool after_clearly_different;
    };
    std::optional<Stretch> equal;
    bool different = false;          // somewhere before
    bool clearly_different = false;  // in the last piece where that is known
    // Whether the sides differ right outside a stretch. If not, they are only too close there for
    // 30 digits, as cos(sin(x) + x/x) and 1 are within 10^-8 of 3π/2. With 16 digits, sin(x) + x/x
    // is 0 at three places so close to it, and the sides seem to be equal between those.
    const auto really_ends = [&comparison](const Stretch& stretch, bool before_different) {
        const double step = 0.01 * (stretch.to - stretch.from);
        if (!std::isfinite(step)) return true;
        return (stretch.after_different && !comparison.seem_equal(stretch.from - step)) ||
               (before_different && !comparison.seem_equal(stretch.to + step));
    };
    for (std::size_t i = 0; i + 1 < ends.size(); ++i) {
        const double a = ends[i];
        const double b = ends[i + 1];
        if (!(a < b)) continue;
        const bool look = ends.size() <= kMostCompared || comparison.can_be_equal(a, b);
        const std::optional<bool> same = look ? comparison.are_equal(a, b) : false;
        if (!same) continue;
        if (*same) {
            if (!equal) equal = Stretch{a, b, different, clearly_different};
            equal->to = b;
            continue;
        }
        // Next to a stretch, the sides begin to differ clearly.
        different = true;
        clearly_different = comparison.clearly_differ(a, b);
        if (equal && (equal->after_clearly_different || clearly_different) &&
            really_ends(*equal, true)) {
            return Truth::AlongAPiece;
        }
        equal.reset();
    }
    if (!equal) return Truth::AtSingleX;
    if (!different) return Truth::Everywhere;
    return equal->after_clearly_different && really_ends(*equal, false) ? Truth::AlongAPiece
                                                                        : Truth::AtSingleX;
}

}  // namespace calc::sheet
