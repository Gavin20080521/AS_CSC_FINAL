#include "calc/sheet/bounds.hpp"

#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <limits>
#include <memory>
#include <numbers>
#include <optional>
#include <span>
#include <utility>

#include "calc/expr/builtins.hpp"
#include "calc/sheet/special.hpp"
#include "root_exponent.hpp"

namespace calc::sheet {
namespace {

constexpr double kInfinity = std::numeric_limits<double>::infinity();
constexpr double kNoValue = std::numeric_limits<double>::quiet_NaN();
// The bounds are moved apart by this much of their size, which is more than rounding does, and by
// this much at least: numbers smaller than 10^-308 have fewer digits.
constexpr double kRounding = 1e-12;
constexpr double kLeast = 1e-300;
// The sine of a larger angle can be anything: too few digits of the angle are left.
constexpr double kLargestAngle = 1e13;

// Where the values of a part lie: from `low` to `high`. Or, if low > high, everywhere except
// between `high` and `low`, as those of 1/x do, which are up to -1 or from 1 for x from -1 to 1.
struct Bounds {
    double low = 0;
    double high = 0;

    bool has_gap() const { return low > high; }
    bool contains(double y) const {
        return has_gap() ? y <= high || low <= y : low <= y && y <= high;
    }
};
constexpr Bounds kAnything{-kInfinity, kInfinity};
// Nothing if the part has no value for any x, as √x has none from -2 to -1.
using MaybeBounds = std::optional<Bounds>;

// Everywhere except between `high` and `low`; without a gap if the two pieces meet, or if there is
// nothing below or above it.
Bounds with_gap(double low, double high) {
    if (high == -kInfinity) return {low, kInfinity};
    if (low == kInfinity) return {-kInfinity, high};
    return low > high ? Bounds{low, high} : kAnything;
}

Bounds negated(Bounds a) { return {-a.high, -a.low}; }

Bounds sum(Bounds a, Bounds b) {
    if (a.has_gap() && b.has_gap()) return kAnything;
    const Bounds result{a.low + b.low, a.high + b.high};
    return a.has_gap() || b.has_gap() ? with_gap(result.low, result.high) : result;
}

// 0 times infinity is 0: infinity only stands for numbers as large as you like.
double times(double a, double b) { return a == 0 || b == 0 ? 0 : a * b; }

Bounds product(Bounds a, Bounds b) {
    if (b.has_gap()) std::swap(a, b);
    if (b.has_gap()) return kAnything;
    if (!a.has_gap()) {
        const auto [low, high] = std::minmax({times(a.low, b.low), times(a.low, b.high),
                                              times(a.high, b.low), times(a.high, b.high)});
        return {low, high};
    }
    if (b.contains(0)) return kAnything;
    if (b.high < 0) {
        a = negated(a);
        b = negated(b);
    }
    return with_gap(times(a.low, a.low < 0 ? b.high : b.low),
                    times(a.high, a.high < 0 ? b.low : b.high));
}

MaybeBounds reciprocal(Bounds a) {
    if (a.low == 0 && a.high == 0) return std::nullopt;
    const double low = a.high == 0 ? -kInfinity : 1 / a.high;
    const double high = a.low == 0 ? kInfinity : 1 / a.low;
    const bool gap = a.has_gap() ? a.contains(0) : a.low < 0 && 0 < a.high;
    return gap ? with_gap(low, high) : Bounds{low, high};
}

// The values of a function that rises, and has values from `from` to `to`.
template <typename Function>
MaybeBounds rising(Bounds a, double from, double to, const Function& f) {
    double low = a.low;
    double high = a.high;
    if (a.has_gap()) {  // the part below the gap or the one above it, or both
        const bool below = from <= a.high;
        const bool above = a.low <= to;
        if (below) low = from;
        if (above) high = to;
        if (!below && !above) return std::nullopt;
    }
    low = std::max(low, from);
    high = std::min(high, to);
    if (low > high) return std::nullopt;
    return Bounds{f(low), f(high)};
}

Bounds absolute(Bounds a) {
    if (a.has_gap()) return {a.contains(0) ? 0 : std::min(-a.high, a.low), kInfinity};
    const double low = std::fabs(a.low);
    const double high = std::fabs(a.high);
    return {a.contains(0) ? 0 : std::min(low, high), std::max(low, high)};
}

// base^n for a number n. The power of a negative number is `negative` times that of the positive
// one: -1 for n = 3 and for a cube root, 1 for n = 4. NaN if it has none, as for a square root.
MaybeBounds power(Bounds base, double n, double negative) {
    if (n == 0) return Bounds{1, 1};
    if (n < 0) {
        const MaybeBounds below = power(base, -n, negative);
        return below ? reciprocal(*below) : std::nullopt;
    }
    if (negative == 1) base = absolute(base);
    return rising(base, negative == -1 ? -kInfinity : 0, kInfinity,
                  [n](double x) { return std::copysign(std::pow(std::fabs(x), n), x); });
}

class BoundsFinder {
  public:
    explicit BoundsFinder(expr::AngleMode angle_mode) : angle_mode_(angle_mode) {}

    // Whether each part that was looked at has a value for every value of those inside it, and no
    // pole.
    bool all_have_values() const { return !gap_; }

    // `x` is where the parameter lies.
    MaybeBounds of(const Expression& e, Bounds x) const {
        const MaybeBounds found = calculated(e, x);
        // Infinite bounds are those of a pole, of ln(x) at 0 or of a number too large for a double.
        if (!found || !std::isfinite(found->low) || !std::isfinite(found->high) ||
            found->has_gap()) {
            gap_ = true;
        }
        if (!found || e.parts.empty()) return found;
        if (std::isnan(found->low) || std::isnan(found->high)) return kAnything;
        const double low = found->low - kRounding * std::fabs(found->low) - kLeast;
        const double high = found->high + kRounding * std::fabs(found->high) + kLeast;
        return found->has_gap() ? with_gap(low, high) : Bounds{low, high};
    }

  private:
    // Of an exponent, or of the n of root(x, n). One without x is the number that evaluate() takes
    // it to be: 1.5/0.003 is 500, and x^500 has a value for every x.
    MaybeBounds of_exponent(const ExpressionPtr& e, Bounds x) const {
        if (x.low == x.high || !uses_of(*e).parameter) {
            const auto value = evaluate({.expression = e}, angle_mode_, x.low);
            return value ? MaybeBounds(Bounds{*value, *value}) : std::nullopt;
        }
        return of(*e, x);
    }

    MaybeBounds calculated(const Expression& e, Bounds x) const {
        switch (e.kind) {
            case Kind::Number:
            case Kind::Constant:
            case Kind::Ans:
            case Kind::Variable:
                return Bounds{e.value, e.value};
            case Kind::Parameter:
                return x;
            case Kind::Special:
                return special(e, x);
            case Kind::Derivative:  // the sheet calculates them first
            case Kind::Integral:
            case Kind::Complex:  // the functions below do not come here with one
                gap_ = true;
                return kAnything;
            default:
                break;
        }
        const MaybeBounds a = of(*e.parts[0], x);
        if (!a) return a;
        if (e.kind == Kind::Negate) return negated(*a);
        if (e.kind == Kind::Call) return of(*e.parts[1], *a);
        if (e.kind == Kind::Builtin && e.builtin->id != expr::Builtin::Root) {
            return builtin(e.builtin->id, *a);
        }
        const bool is_exponent = e.kind == Kind::Power || e.kind == Kind::Builtin;
        const MaybeBounds b = is_exponent ? of_exponent(e.parts[1], x) : of(*e.parts[1], x);
        if (!b) return b;
        switch (e.kind) {
            case Kind::Add:
                return sum(*a, *b);
            case Kind::Subtract:
                return sum(*a, negated(*b));
            case Kind::Multiply:
                return product(*a, *b);
            case Kind::Divide: {
                const MaybeBounds one_over_b = reciprocal(*b);
                return one_over_b ? MaybeBounds(product(*a, *one_over_b)) : std::nullopt;
            }
            case Kind::Power:
                return raised(e, *a, *b, x);
            default:  // root(x, n)
                if (b->low != b->high || !(b->low >= 1)) return kAnything;
                if (std::fmod(b->low, 2) == 0 && a->low < 0) gap_ = true;
                return power(*a, 1 / b->low, std::fmod(b->low, 2) == 0 ? kNoValue : -1);
        }
    }

    // 5! or P(X < x), which is a probability whatever x is.
    MaybeBounds special(const Expression& e, Bounds x) const {
        if (is_min_or_max(e)) {
            const MaybeBounds a = of(*e.parts[0], x);
            const MaybeBounds b = of(*e.parts[1], x);
            if (!a || !b) return std::nullopt;
            if (a->has_gap() || b->has_gap()) return kAnything;
            return e.special->id == SpecialId::Greatest
                       ? Bounds{std::max(a->low, b->low), std::max(a->high, b->high)}
                       : Bounds{std::min(a->low, b->low), std::min(a->high, b->high)};
        }
        const auto changes = [](const ExpressionPtr& part) { return uses_of(*part).parameter; };
        const ExpressionPtr all = std::make_shared<const Expression>(e);
        const auto value = evaluate({.expression = all}, angle_mode_, x.low);
        if (std::ranges::none_of(e.parts, changes)) {
            return value ? MaybeBounds(Bounds{*value, *value}) : std::nullopt;
        }
        for (const ExpressionPtr& part : e.parts) {
            const bool no_end = part->kind == Kind::Number && std::isinf(part->value);
            if (!no_end && !of(*part, x)) return std::nullopt;
        }
        const bool probability =
            e.special->id == SpecialId::Between || e.special->id == SpecialId::Exactly;
        const std::span<const ExpressionPtr> numbers = std::span(e.parts).subspan(own_parts(e));
        if (!probability || std::ranges::any_of(numbers, changes)) return kAnything;
        if (!value) gap_ = true;  // a standard deviation of -1
        return Bounds{0, 1};
    }

    MaybeBounds raised(const Expression& e, Bounds base, Bounds exponent, Bounds x) const {
        // Below 0, only some powers have a value; and 0^b is 0 or 1.
        if (!(exponent.low == exponent.high)) {
            if (!(base.low > 0)) gap_ = true;
            if (base.has_gap() || base.low < -kLeast) return kAnything;
            const MaybeBounds log = builtin(expr::Builtin::Ln, base);  // a^b = e^(b ln(a))
            if (!log) return kAnything;                                // 0^b
            return builtin(expr::Builtin::Exp, product(exponent, *log));
        }
        const double n = exponent.low;
        double negative = kNoValue;
        if (std::trunc(n) == n) {
            negative = std::fmod(n, 2) == 0 ? 1 : -1;
        } else if (const Expression* const written = written_quotient(*e.parts[1])) {
            const MaybeBounds above = of_exponent(written->parts[0], x);
            const MaybeBounds below = of_exponent(written->parts[1], x);
            const auto fraction =
                above && below ? root_exponent(above->low, below->low) : std::nullopt;
            if (fraction && std::fmod(fraction->below, 2) != 0) {
                negative = std::fmod(fraction->above, 2) == 0 ? 1 : -1;
            }
        }
        if (std::isnan(negative) && base.low < 0) gap_ = true;
        return power(base, n, negative);
    }

    MaybeBounds builtin(expr::Builtin id, Bounds a) const {
        const auto everywhere = [&a](double (*f)(double)) {
            return rising(a, -kInfinity, kInfinity, f);
        };
        if (id == expr::Builtin::Sqrt && a.low < 0) gap_ = true;
        if ((id == expr::Builtin::Asin || id == expr::Builtin::Acos) &&
            !(a.low >= -1 && a.high <= 1)) {
            gap_ = true;
        }
        switch (id) {
            case expr::Builtin::Sqrt:
                return rising(a, 0, kInfinity, [](double x) { return std::sqrt(x); });
            case expr::Builtin::Cbrt:
                return everywhere([](double x) { return std::cbrt(x); });
            case expr::Builtin::Abs:
                return absolute(a);
            case expr::Builtin::Exp:
                return everywhere([](double x) { return std::exp(x); });
            case expr::Builtin::Ln:
                if (!a.has_gap() && a.high <= 0) return std::nullopt;
                return rising(a, 0, kInfinity, [](double x) { return std::log(x); });
            case expr::Builtin::Log:
                if (!a.has_gap() && a.high <= 0) return std::nullopt;
                return rising(a, 0, kInfinity, [](double x) { return std::log10(x); });
            case expr::Builtin::Sin:
                return wave(a, 0.25, expr::sine);
            case expr::Builtin::Cos:
                return wave(a, 0, expr::cosine);
            case expr::Builtin::Tan:
                return tangent(a);
            case expr::Builtin::Asin:
                return rising(a, -1, 1, [this](double x) { return expr::arcsine(x, angle_mode_); });
            case expr::Builtin::Acos: {
                const auto turned =
                    rising(a, -1, 1, [this](double x) { return -expr::arccosine(x, angle_mode_); });
                return turned ? MaybeBounds(negated(*turned)) : std::nullopt;
            }
            case expr::Builtin::Atan:
                return rising(a, -kInfinity, kInfinity,
                              [this](double x) { return expr::arctangent(x, angle_mode_); });
            default:  // constants are never called
                return kAnything;
        }
    }

    double turn() const {
        return angle_mode_ == expr::AngleMode::Degrees ? 360 : 2 * std::numbers::pi;
    }
    // Whether an angle from a.low to a.high is ever `part` of a turn, or that and some whole turns.
    bool passes(Bounds a, double part, double turn) const {
        return std::floor(a.high / turn - part) != std::floor(a.low / turn - part);
    }
    static bool is_known(Bounds angle) {
        return !angle.has_gap() && std::fabs(angle.low) < kLargestAngle &&
               std::fabs(angle.high) < kLargestAngle;
    }

    // Of a sine or cosine that is 1 at `top` of a turn, and -1 half a turn from there
    Bounds wave(Bounds a, double top, double (*f)(double, expr::AngleMode)) const {
        if (!is_known(a) || a.high - a.low >= turn()) return {-1, 1};
        const auto [low, high] = std::minmax({f(a.low, angle_mode_), f(a.high, angle_mode_)});
        return {passes(a, top + 0.5, turn()) ? -1 : low, passes(a, top, turn()) ? 1 : high};
    }

    Bounds tangent(Bounds a) const {
        const double half = turn() / 2;
        if (!is_known(a) || a.high - a.low >= half) return kAnything;
        const std::optional<double> low = expr::tangent(a.low, angle_mode_);
        const std::optional<double> high = expr::tangent(a.high, angle_mode_);
        if (!low || !high) return kAnything;
        return passes(a, 0.5, half) ? with_gap(*low, *high) : Bounds{*low, *high};
    }

    expr::AngleMode angle_mode_;
    mutable bool gap_ = false;  // there can be one
};

}  // namespace

bool can_be_equal(const Prepared& left, const Prepared& right, expr::AngleMode angle_mode,
                  double from, double to) {
    if (left.complex || right.complex) return true;
    const BoundsFinder finder(angle_mode);
    const MaybeBounds a = finder.of(*left.expression, {from, to});
    const MaybeBounds b = finder.of(*right.expression, {from, to});
    if (!a || !b) return false;
    if (a->has_gap()) return b->has_gap() || a->contains(b->low) || a->contains(b->high);
    if (b->has_gap()) return b->contains(a->low) || b->contains(a->high);
    return std::max(a->low, b->low) <= std::min(a->high, b->high);
}

bool has_no_gap(const Prepared& f, expr::AngleMode angle_mode, double from, double to) {
    if (f.complex) return false;
    const BoundsFinder finder(angle_mode);
    return finder.of(*f.expression, {from, to}) && finder.all_have_values();
}

}  // namespace calc::sheet
