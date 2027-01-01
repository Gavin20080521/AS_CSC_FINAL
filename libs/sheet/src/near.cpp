#include "calc/sheet/near.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <numbers>
#include <optional>
#include <utility>

#include "calc/expr/builtins.hpp"
#include "calc/expr/wide.hpp"
#include "calc/sheet/special.hpp"
#include "root_exponent.hpp"

namespace calc::sheet {
namespace {

using expr::kHalfPi;
using expr::SineCosine;
using expr::Wide;

constexpr double kNoValue = std::numeric_limits<double>::quiet_NaN();
constexpr double kEpsilon = std::numeric_limits<double>::epsilon();
constexpr Wide kRadians{std::numbers::pi / 180, 2.9486522708701687e-19};   // in one degree
constexpr Wide kDegrees{180 / std::numbers::pi, -1.9878495670576283e-15};  // in one radian
constexpr Wide kPerLn10{0.4342944819032518, 1.098319650216765e-17};        // 1/ln(10)
constexpr Wide kPi{std::numbers::pi, 1.2246467991473532e-16};
constexpr Wide kE{std::numbers::e, 1.4456468917292502e-16};
// x^n is x·x·… for a whole number n up to this: that keeps all 30 digits.
constexpr double kMostProducts = 8;
// How far a Wide can be from the exact value, for 1: √2·√2 is 2 up to this.
constexpr double kRoundingOfWide = 0x1p-100;

// is_known_near() changes the last digits by this times the value, which is more than rounding
// does: those of a Wide, which has about 105 binary digits, and of the functions, which have
// about 52.
constexpr double kLastOfWide = 0x1p-98;
constexpr double kLastOfDoubles = 0x1p-50;
constexpr double kLastOfFunctions = 0x1p-48;
// And by this at least: numbers smaller than 10^-308 have fewer digits.
constexpr double kLastOfAll = 1e-321;
constexpr double kAlmostTooSmall = 1e-300;

// A part of the expression, at the place and at place + distance.
struct Near {
    double value = kNoValue;  // at place + distance
    Wide there{};             // at the place; or 0 if it has no value there
    Wide change{kNoValue};    // value - there
    // How much `there` changes if the place is moved by its rounding. With its sign: next to 0,
    // that of x and that of sin(x) cancel in x - sin(x).
    double shift = 0;
    // `there` can be this far from the exact value, because numbers in the formula and the values
    // of functions are rounded. NaN if the part has no value at the place.
    double rounding = kNoValue;
    // Whether `value` is there + change and has no digits of its own. e^-80 has them, next to the
    // place 0, where e^x is 1.
    bool only_sum = false;
    // How much of the last digit of a double `change` can be wrong because the function itself is
    // rounded. Next to the place that is very little: see rounding_at().
    double change_rounding = 1;

    // `there` can be this far from what is meant.
    double uncertainty() const { return std::fabs(shift) + rounding; }
};

// The value at place + distance with 30 digits. Not where there + change has lost its digits: at a
// distance of 80 from 1, e^-x is 10^-35 times what it is there.
Wide value_of(const Near& a) {
    const Wide value = a.there + a.change;
    return std::fabs(value.high - a.value) <= 1e-15 * std::fabs(a.value) ? value : Wide{a.value};
}

// A part that only has a value at place + distance, as 1/x next to 0.
Near without_place(Wide value) { return {.value = value.high, .change = value}; }

// A number that is not 0 but too small for a double, as x^3 is at 10^-120, is the smallest double
// with its sign: then is_known_near() sees that it can be anything that small.
Wide not_0(Wide value, bool negative) {
    constexpr double kSmallest = std::numeric_limits<double>::denorm_min();
    return value.high == 0 ? Wide{negative ? -kSmallest : kSmallest} : value;
}

bool is_too_small(double value) { return value != 0 && std::fabs(value) < kLastOfAll; }

// Whether the value of a power at the place says what it is elsewhere: not if it is too large for a
// double, or so small that it has lost digits. 2^-x is 0 at 2000, but not at 1000.
bool is_good_place(Wide there) {
    return std::isfinite(there.high) && std::fabs(there.high) >= kAlmostTooSmall;
}

// How far a number can be from the one that it stands for. 0.1, √2 and π are rounded; 3 and 0.25,
// with 30 binary digits or fewer, are not.
double rounding_of(double x) {
    int exponent = 0;
    const double digits = std::frexp(x, &exponent) * 0x1p30;
    return std::trunc(digits) == digits ? 0 : kEpsilon * std::fabs(x);
}

Near constant(double value) { return {value, {value}, {}, 0, rounding_of(value)}; }

// A constant with 30 digits. In degrees, acos(0) is π/2 times 180/π, which is 90 up to them.
Near wide_constant(Wide value) {
    return {value.high, value, {}, 0, kRoundingOfWide * std::fabs(value.high)};
}

Near negated(const Near& a) {
    return {-a.value, -a.there, -a.change, -a.shift, a.rounding, a.only_sum, a.change_rounding};
}

Near sum(const Near& a, const Near& b) {
    Near result{.value = a.value + b.value,
                .there = a.there + b.there,
                .change = a.change + b.change,
                .shift = a.shift + b.shift,
                .rounding = a.rounding + b.rounding};
    // 0 at the place up to rounding is taken to be exactly 0. But if the numbers have few digits
    // left themselves, as sin(10^12) has, being this close to 0 says nothing.
    const double size = std::max(std::fabs(a.there.high), std::fabs(b.there.high));
    const double uncertainty = result.uncertainty() + kRoundingOfWide * size;
    if (std::fabs(result.there.high) <= uncertainty && uncertainty <= 1e-6 * size) {
        result.there = {};
        result.shift = result.rounding = 0;
    }
    const double largest = std::max(std::fabs(a.value), std::fabs(b.value));
    if (largest > kEpsilon * size) {
        result.value = (result.there + result.change).high;
        result.only_sum = true;
    } else {
        result.change = Wide{result.value} - result.there;
    }
    return result;
}

// `result`, whose change is the sum of two numbers up to `largest`. If they cancel so much that
// fewer digits of it are left than the value has, it is what the value says: for x^2 e^-x, at 100
// from the place 0.
Near with_digits(Near result, double largest) {
    if (kEpsilon * largest > std::fabs(result.value)) {
        result.change = Wide{result.value} - result.there;
    }
    return result;
}

Near product(const Near& a, const Near& b) {
    if (a.value * b.value == 0 && a.value != 0 && b.value != 0) {
        return without_place(not_0({}, (a.value < 0) != (b.value < 0)));
    }
    const Wide first = a.there * b.change;
    const Wide second = a.change * value_of(b);
    return with_digits(
        {.value = a.value * b.value,
         .there = a.there * b.there,
         .change = first + second,
         .shift = a.there.high * b.shift + b.there.high * a.shift,
         .rounding = std::fabs(a.there.high) * b.rounding + std::fabs(b.there.high) * a.rounding},
        std::max(std::fabs(first.high), std::fabs(second.high)));
}

Near quotient(const Near& a, const Near& b) {
    if (b.value == 0) return {};
    if (std::isinf(b.value) && std::isfinite(a.value) && a.value != 0) {
        return without_place(not_0({}, (a.value < 0) != (b.value < 0)));
    }
    const Wide below = value_of(b);
    // A pole, or a hole as in sin(x)/x at 0
    if (b.there.high == 0) {
        const Wide value = value_of(a) / below;
        if (a.value == 0) return without_place(value);
        return without_place(not_0(value, (a.value < 0) != (b.value < 0)));
    }
    const Wide there = a.there / b.there;
    const Wide second = there * b.change;
    return with_digits(
        {.value = a.value / b.value,
         .there = there,
         .change = (a.change - second) / below,
         .shift = (a.shift - there.high * b.shift) / b.there.high,
         .rounding = (a.rounding + std::fabs(there.high) * b.rounding) / std::fabs(b.there.high)},
        std::max(std::fabs(a.change.high), std::fabs(second.high)) / std::fabs(below.high));
}

// A function of `a` whose slope at the place is `slope`. `own` is the rounding of the function
// itself.
Near function_of(const Near& a, double value, Wide there, Wide change, double slope, double own) {
    return {value, there, change, slope * a.shift, std::fabs(slope) * a.rounding + own};
}

// The same if its value is only known as there + change.
Near function_of(const Near& a, Wide there, Wide change, double slope, double own) {
    Near result = function_of(a, (there + change).high, there, change, slope, own);
    result.only_sum = true;
    return result;
}

// The `change_rounding` of e^u - 1, ln(1 + u), sin(u) and the like, for which wide.hpp has 30
// digits of u and u² up to `limit`, and 16 of what is left.
double rounding_at(double u, double limit) { return std::fabs(u) < limit ? u * u : 1; }
constexpr double kExponentialLimit = 0.1;
constexpr double kLogarithmLimit = 0.02;
constexpr double kAngleLimit = 0.3;

Near square_root(const Near& a) {
    const Wide value = square_root(value_of(a));
    if (a.there.high < 0) return without_place(value);
    if (a.there.high == 0) return {value.high, {}, value, 0, a.rounding};
    const Wide there = square_root(a.there);
    return function_of(a, value.high, there, a.change / (value + there), 1 / (2 * there.high), 0);
}

// How far the value of a function can be from the exact one. Next to 1, a power is known better:
// what it differs from 1 by has all its digits.
double rounding_of_power(Wide there) {
    const double size = std::fabs(there.high);
    return kEpsilon * (std::fabs(size - 1) < 0.09 ? std::fabs(size - 1) : size);
}

// A power whose value is `there` at the place, and there·e^w at place + distance. Farther away than
// a factor of about 2, or on the other side of 0 (w is NaN), it is `value()`, and the difference
// has all its digits. `w_rounding` is like change_rounding.
template <typename Value>
Near close_power(const Near& base, Wide there, Wide w, double w_rounding, const Value& value,
                 double slope) {
    const double own = rounding_of_power(there);
    if (std::fabs(w.high) < 0.5) {
        Near result = function_of(base, there, there * exponential_less_1(w), slope, own);
        result.change_rounding = std::max({w_rounding, rounding_at(w.high, kExponentialLimit),
                                           own / (kEpsilon * std::fabs(there.high))});
        return result;
    }
    const Wide far = value();
    return function_of(base, far.high, there, far - there, slope, own);
}

// base^exponent for a base above 0. 0 or infinity if it is too small or too large for a double.
Wide power_of(Wide base, Wide exponent) {
    const Wide w = exponent * logarithm(base);
    // Next to 1, what e^w differs from 1 by has all its digits.
    if (std::fabs(w.high) < kExponentialLimit) return exponential(w);
    // pow() is closer than e^w, whose w has 16 digits as ln(base) has: 3^4 is 81, and e^(4 ln(3))
    // is 81.00000000000003. But the logarithm of a base next to 1 has more digits than the base has
    // as a double: (1 + 10^-16)^(10^16) is e, and not 1.
    const bool next_to_1 = std::fabs(base.high - 1) < kLogarithmLimit;
    const double power = next_to_1 ? std::exp(w.high) : std::pow(base.high, exponent.high);
    if (power == 0 || std::isinf(power)) return {power};
    const double more =
        next_to_1 ? w.low
                  : exponent.high * base.low / base.high + exponent.low * std::log(base.high);
    return Wide{power} + Wide{power * more};
}

// The rounding of the exponent matters as well: 100^n changes by 4.6 times what n does.
void add_rounding_of(const Near& exponent, double slope, Near& power) {
    power.shift += slope * exponent.shift;
    power.rounding += std::fabs(slope) * exponent.rounding;
}

// base^exponent for an exponent without x. `negative` is what the power of a negative number is
// multiplied by: -1 for x^3 and for a cube root, 1 for x^4, and NaN for √x.
Near power(const Near& base, const Near& exponent, double negative) {
    const Wide n = exponent.there;
    if (n.low == 0) {
        if (n.high >= 1 && n.high <= kMostProducts && std::trunc(n.high) == n.high) {
            Near result = base;
            for (int i = 1; i < n.high; ++i) result = product(result, base);
            return result;
        }
        if (n.high == 0) return constant(1);  // 0^0 too
        if (n.high == 0.5) return square_root(base);
    }
    const auto raise = [&](Wide x) {
        if (x.high == 0) return Wide{n.high > 0 ? 0 : kNoValue};
        const Wide size = not_0(power_of(x.high < 0 ? -x : x, n), false);
        return x.high < 0 ? size * Wide{negative} : size;
    };
    if (base.there.high == 0 && n.high > 0) {
        const Wide value = raise(base.change);
        return {value.high, {}, value, 0, base.rounding};
    }
    const Wide there = raise(base.there);
    if (!is_good_place(there)) return without_place(raise(value_of(base)));
    const Wide moved = base.change / base.there;
    Near result = close_power(
        base, there, logarithm_of_1_plus(moved) * n,
        exponent.rounding == 0 ? rounding_at(moved.high, kLogarithmLimit) : 1,
        [&] { return raise(value_of(base)); }, n.high * there.high / base.there.high);
    add_rounding_of(exponent, there.high * std::log(std::fabs(base.there.high)), result);
    return result;
}

// base^exponent where the exponent changes too, as in 2^x and x^x.
Near power(const Near& base, const Near& exponent) {
    const Wide log = logarithm(base.there);
    const Wide there = base.there.high > 0 ? power_of(base.there, exponent.there) : Wide{};
    if (!is_good_place(there)) {
        if (!(base.value > 0)) {
            // Every double above 2^53 is a whole number, and even: x^x has no more values there.
            const bool is_whole = std::fabs(exponent.value) < 0x1p53;
            if (base.value < 0 && !is_whole) return {};
            return without_place({std::pow(base.value, exponent.value)});
        }
        const Wide w = value_of(exponent) * logarithm(value_of(base));
        if (!(std::fabs(w.high) < kExponentialLimit)) {
            return without_place(not_0(power_of(value_of(base), value_of(exponent)), false));
        }
        // x^x next to 0: what it differs from 1 by has all its digits.
        Near result = without_place(exponential(w));
        result.change_rounding = std::fabs(w.high);
        return result;
    }
    const Wide w =
        value_of(exponent) * logarithm_of_1_plus(base.change / base.there) + exponent.change * log;
    // (1 + 1/x)^x has all its digits as e^w where 1 + 1/x has lost those of 1/x.
    const auto value = [&] {
        const Wide far = there * exponential(w);
        if (std::isfinite(far.high) && far.high > 0) return far;
        return not_0(base.value > 0 ? power_of(value_of(base), value_of(exponent))
                                    : Wide{std::pow(base.value, exponent.value)},  // (-3)^(-3)
                     false);
    };
    Near result =
        close_power(base, there, w, 1, value, there.high * exponent.there.high / base.there.high);
    add_rounding_of(exponent, there.high * log.high, result);
    return result;
}

Near absolute(const Near& a);

// The larger one of two numbers. If that is not the same one at the place as next to it, both are
// in the result: (a + b + |a - b|)/2.
Near larger(const Near& a, const Near& b) {
    const Near apart = sum(a, negated(b));
    if (std::isnan(apart.value)) return {};
    const bool first = apart.value >= 0;
    const double there = apart.there.high;
    if (std::isnan(there) || there == 0 || (there > 0) == first) return first ? a : b;
    return quotient(sum(sum(a, b), absolute(apart)), constant(2));
}

Near absolute(const Near& a) {
    Near result = a.there.high < 0 ? negated(a) : a;
    if (result.value < 0) {  // on the other side of 0
        const Wide value = -value_of(result);
        result.value = value.high;
        result.change = value - result.there;
    }
    return result;
}

Near exponential(const Near& a) {
    const Wide there = exponential(a.there);
    if (!is_good_place(there)) return without_place(not_0(exponential(value_of(a)), false));
    const Wide less_1 = exponential_less_1(a.change);
    if ((Wide{1} + less_1).high == 0) return without_place(not_0({}, false));  // too small here
    const double own = rounding_of_power(there);
    Near result = function_of(a, there.high * (Wide{1} + less_1).high, there, there * less_1,
                              there.high, own);
    result.change_rounding =
        std::max(rounding_at(a.change.high, kExponentialLimit), own / (kEpsilon * there.high));
    return result;
}

Near logarithm(const Near& a) {
    if (!(a.value > 0)) return {};
    if (!(a.there.high > 0)) return without_place(logarithm(value_of(a)));
    Near known = a;
    Wide there = logarithm(a.there);
    double own = kEpsilon * std::fabs(there.high);
    if (std::fabs(there.high) <= a.uncertainty() / a.there.high) {  // ln(x^2 - 1) at √2
        there = {};
        known.shift = known.rounding = own = 0;
    }
    if (std::fabs(a.change.high) < a.there.high / 2) {
        const Wide moved = a.change / a.there;
        Near result = function_of(known, there, logarithm_of_1_plus(moved), 1 / a.there.high, own);
        result.change_rounding = rounding_at(moved.high, kLogarithmLimit);
        return result;
    }
    const Wide value = logarithm(value_of(a));
    return function_of(known, value.high, there, value - there, 1 / a.there.high, own);
}

// `change`, or what the value says it is where that is closer to 0 and so has more digits: those of
// asin(x) - 10^-7 at 10^-7, from the place 1, are in asin(x).
Wide change_or_rest(Wide change, Wide value, Wide there) {
    return std::fabs(value.high) < std::fabs(change.high) ? value - there : change;
}

// In radians.
Near arcsine(const Near& a) {
    const Wide z = a.there;
    const Wide y = value_of(a);
    const double sign = std::copysign(1.0, z.high);
    if (std::fabs((Wide{1} - z * Wide{sign}).high) <= a.uncertainty()) {
        // asin(1 - t) is π/2 - 2 asin(√(t/2)).
        const Wide there = kHalfPi * Wide{sign};
        const Wide change = arcsine(square_root(a.change * Wide{-sign / 2})) * Wide{-2 * sign};
        const bool far = std::fabs(y.high) < 0.5;
        const Wide value = far ? arcsine(y) : there + change;
        return {value.high, there, change_or_rest(change, value, there), 0,
                0,          !far,  rounding_at(change.high, kAngleLimit)};
    }
    if (!(std::fabs(z.high) < 1)) return without_place(arcsine(y));
    const Wide there = arcsine(z);
    // The sine of asin(y) - asin(z) is y √(1 - z²) - z √(1 - y²).
    const Wide cos_z = square_root((Wide{1} - z) * (Wide{1} + z));
    const Wide cos_y = square_root((Wide{1} - y) * (Wide{1} + y));
    const bool close = y.high * z.high + cos_y.high * cos_z.high > 0;  // less than 90 degrees away
    const Wide value = arcsine(y);
    const Wide change =
        close ? change_or_rest(arcsine(a.change * (cos_z + z * (y + z) / (cos_y + cos_z))), value,
                               there)
              : value - there;
    Near result =
        function_of(a, value.high, there, change, 1 / cos_z.high, kEpsilon * std::fabs(there.high));
    if (close) result.change_rounding = rounding_at(change.high, kAngleLimit);
    return result;
}

// In radians.
Near arctangent(const Near& a) {
    const Wide y = value_of(a);
    const Wide value = arctangent(y);
    const Wide there = arctangent(a.there);
    // The tangent of atan(y) - atan(z) is (y - z)/(1 + yz).
    const Wide below = Wide{1} + y * a.there;
    const Wide change =
        below.high > 0 ? change_or_rest(arctangent(a.change / below), value, there) : value - there;
    Near result = function_of(a, value.high, there, change, 1 / (1 + a.there.high * a.there.high),
                              kEpsilon * std::fabs(there.high));
    if (below.high > 0) result.change_rounding = rounding_at(change.high, kAngleLimit);
    return result;
}

// What is changed in each part of the expression: at random, to see what depends on it, or to 0.
enum class Changed { Nothing, LastDigits, TooSmall, TooSmallTo0 };

class NearEvaluator {
  public:
    // Each `seed` stands for another change.
    NearEvaluator(expr::AngleMode angle_mode, Place kind, Changed changed, std::uint32_t seed)
        : degrees_(angle_mode == expr::AngleMode::Degrees),
          kind_(kind),
          changed_(changed),
          size_((seed + 2) % 3),
          random_(seed) {
        random();  // the first numbers for the seeds 1, 2 and 3 are almost the same
    }

    // `x` is what the parameter stands for: in f(2x), the x of f is 2x.
    Near part(const Expression& e, const Near& x) const {
        Near result = calculated(e, x);
        was_too_small_ = was_too_small_ || is_too_small(result.value);
        if (changed_ == Changed::LastDigits) change_last_digits(result, e);
        if (changed_ == Changed::TooSmall && e.kind != Kind::Parameter) change_too_small(result);
        if (changed_ == Changed::TooSmallTo0 && is_too_small(result.value)) {
            result = without_place({});
        }
        // So that nothing is taken to be 0. NaN stays NaN.
        if (kind_ == Place::Itself) result.rounding *= 0;
        return result;
    }

    // Whether a part was too small for a double.
    bool was_too_small() const { return was_too_small_; }
    // Whether an angle was too large to have any digits left.
    bool has_lost_angle() const { return has_lost_angle_; }

  private:
    // A value too small for a double is another one of the same sign, up to 10^-284: the first
    // `seed` stands for smaller ones than the third. One that has lost digits because it is almost
    // too small gets others.
    void change_too_small(Near& a) const {
        if (a.value == 0 || !(std::fabs(a.value) < kAlmostTooSmall)) return;
        const double other = is_too_small(a.value)
                                 ? a.value * std::pow(10, 13 * (size_ + std::fabs(random())))
                                 : a.value + kLastOfAll * random();
        a = without_place(Wide{other});
    }

    // Changes the last digits of the value of `e` at random, by more than rounding does.
    void change_last_digits(Near& a, const Expression& e) const {
        const auto is_product = [](const Expression& n) {
            return n.kind == Kind::Number && n.value <= kMostProducts &&
                   std::trunc(n.value) == n.value;
        };
        switch (e.kind) {
            case Kind::Parameter:
                return;
            case Kind::Number:
            case Kind::Constant:
            case Kind::Ans:
            case Kind::Variable:
                a.there = a.there + Wide{a.rounding * random()};
                a.value = a.there.high;
                a.rounding *= 2;  // it can be this far from the number that is meant now
                return;
            case Kind::Power:
                if (is_product(*e.parts[1])) break;
                return change(a, kLastOfFunctions);
            case Kind::Builtin:
                if (e.builtin->id == expr::Builtin::Sqrt || e.builtin->id == expr::Builtin::Abs) {
                    break;
                }
                return change(a, kLastOfFunctions);
            case Kind::Special:
                if (is_min_or_max(e)) break;
                return change(a, kLastOfFunctions);
            default:
                break;
        }
        change(a, kLastOfWide);
    }
    void change(Near& a, double last_digits) const {
        // For a function at the place, `rounding` says how large they are, if it is not too large
        // itself.
        const double rounding = kLastOfFunctions / kEpsilon * a.rounding;
        const double there = last_digits == kLastOfFunctions && std::isfinite(rounding)
                                 ? rounding
                                 : last_digits * std::fabs(a.there.high);
        const Wide there_moves{there * random()};
        Wide change_moves;
        if (a.change.high != 0) {  // a part without x stays the same everywhere
            // The change of e^x from 0 to -40 is e^-40 - 1, and only e^-40 is rounded in it.
            const bool rest = last_digits == kLastOfFunctions && !a.only_sum &&
                              std::fabs(a.value) < std::fabs(a.change.high);
            const double own =
                rest ? kLastOfWide : std::max(kLastOfWide, last_digits * a.change_rounding);
            change_moves = a.change * Wide{own * random()} + Wide{kLastOfAll * random()};
            if (rest)
                change_moves = change_moves + Wide{last_digits * random() * a.value} - there_moves;
        }
        a.there = a.there + there_moves;
        a.change = a.change + change_moves;
        a.rounding += there;
        if (a.only_sum) {
            a.value = (a.there + a.change).high;
        } else {
            const double own = std::max(last_digits, kLastOfDoubles) * std::fabs(a.value);
            const double moves = (there_moves + change_moves).high;
            const double value = a.value + std::clamp(moves, -own - kLastOfAll, own + kLastOfAll);
            // However small it is, it keeps its sign: √(e^x) has a value at -1000 too.
            const bool same = std::signbit(value) == std::signbit(a.value);
            a.value = same || a.value == 0 ? value : -value;
            if (!same) a.change = Wide{a.value} - a.there;
        }
    }

    expr::AngleMode angle_mode() const {
        return degrees_ ? expr::AngleMode::Degrees : expr::AngleMode::Radians;
    }

    static bool is_e(const Expression& e) {
        return e.kind == Kind::Constant && e.builtin->id == expr::Builtin::E;
    }

    // From -1 to 1. The next number of a simple series (a linear congruential generator).
    double random() const {
        random_ = random_ * 1664525 + 1013904223;
        return static_cast<double>(random_) * 0x1p-31 - 1;
    }

    Near calculated(const Expression& e, const Near& x) const {
        const auto operand = [&](std::size_t i) { return part(*e.parts[i], x); };
        switch (e.kind) {
            case Kind::Number:
            case Kind::Ans:
            case Kind::Variable:
                return constant(e.value);
            case Kind::Constant:
                return wide_constant(is_e(e) ? kE : kPi);
            case Kind::Parameter:
                return x;
            case Kind::Negate:
                return negated(operand(0));
            case Kind::Add:
                return sum(operand(0), operand(1));
            case Kind::Subtract:
                return sum(operand(0), negated(operand(1)));
            case Kind::Multiply:
                return product(operand(0), operand(1));
            case Kind::Divide: {
                const Near below = operand(1);
                // 1/x^2 at 10^-170, where x^2 is too small for a double, can be of any size.
                constexpr double kFewDigits = 1e-316;
                if (changed_ == Changed::LastDigits && std::fabs(below.value) < kFewDigits)
                    return {};
                return quotient(operand(0), below);
            }
            case Kind::Power:
                return raised(e, operand(0), operand(1), x);
            case Kind::Builtin:
                return builtin(e, operand(0), x);
            case Kind::Call:
                return part(*e.parts[1], operand(0));
            case Kind::Special:
                return special(e, x);
            case Kind::Derivative:  // the sheet calculates them first
            case Kind::Integral:
            case Kind::Column:  // only in tables
            case Kind::List:
            case Kind::Dots:
            case Kind::Index:
            case Kind::NamedList:
            case Kind::NamedMatrix:
            case Kind::Complex:
                break;
        }
        return {};
    }

    Near raised(const Expression& e, const Near& base, const Near& exponent, const Near& x) const {
        if (std::isnan(base.value) || std::isnan(exponent.value)) return {};
        if (exponent.change.high != 0) {
            return is_e(*e.parts[0]) ? exponential(exponent) : power(base, exponent);
        }
        // Whole with 16 digits is whole, as it is for evaluate(): 1.5/0.003 is 500.
        const double n = evaluate({.expression = e.parts[1]}, angle_mode(), x.value).value_or(0.5);
        if (std::trunc(n) == n) return power(base, constant(n), std::fmod(n, 2) == 0 ? 1 : -1);
        double negative = kNoValue;
        if (const Expression* const written = written_quotient(*e.parts[1])) {
            const auto fraction =
                root_exponent(part(*written->parts[0], x).value, part(*written->parts[1], x).value);
            if (fraction && std::fmod(fraction->below, 2) != 0) {
                negative = std::fmod(fraction->above, 2) == 0 ? 1 : -1;
            }
        }
        return power(base, exponent, negative);
    }

    Near builtin(const Expression& e, const Near& a, const Near& x) const {
        switch (e.builtin->id) {
            case expr::Builtin::Sqrt:
                return square_root(a);
            case expr::Builtin::Cbrt:
                return power(a, quotient(constant(1), constant(3)), -1);
            case expr::Builtin::Root: {
                const double n = part(*e.parts[1], x).value;
                if (!(n >= 1) || std::trunc(n) != n) return {};
                return power(a, quotient(constant(1), constant(n)),
                             std::fmod(n, 2) == 0 ? kNoValue : -1);
            }
            case expr::Builtin::Abs:
                return absolute(a);
            case expr::Builtin::Exp:
                return exponential(a);
            case expr::Builtin::Ln:
                return logarithm(a);
            case expr::Builtin::Log:
                return scaled(logarithm(a), kPerLn10);
            case expr::Builtin::Sin:
            case expr::Builtin::Cos:
            case expr::Builtin::Tan:
                return trigonometric(e.builtin->id, a);
            case expr::Builtin::Asin:
                return in_unit(arcsine(a));
            case expr::Builtin::Acos: {
                const Near angle = arcsine(a);
                Near rest = sum(wide_constant(kHalfPi), negated(angle));
                rest.change_rounding = angle.change_rounding;
                return in_unit(rest);
            }
            case expr::Builtin::Atan:
                return in_unit(arctangent(a));
            default:  // constants are never called
                return {};
        }
    }

    // 5! or P(X < x): with the digits of a double, and no more.
    Near special(const Expression& e, const Near& x) const {
        if (is_min_or_max(e)) {
            const Near a = part(*e.parts[0], x);
            const Near b = part(*e.parts[1], x);
            return e.special->id == SpecialId::Greatest ? larger(a, b)
                                                        : negated(larger(negated(a), negated(b)));
        }
        if (!has_special_value(e)) return {};
        std::array<Near, kMostSpecialParts> parts{};
        const std::size_t count = e.parts.size();
        for (std::size_t i = 0; i < count; ++i) parts[i] = part(*e.parts[i], x);
        const auto value_with = [&](const auto& number) {
            std::array<double, kMostSpecialParts> values{};
            for (std::size_t i = 0; i < count; ++i) {
                values[i] = number(parts[i]);
                if (std::isnan(values[i])) return kNoValue;
            }
            return special_value(e, {values.data(), count}, angle_mode()).value_or(kNoValue);
        };
        const double value = value_with([](const Near& a) { return a.value; });
        if (std::isnan(value)) return {};
        const double there = value_with(
            [](const Near& a) { return std::isnan(a.rounding) ? kNoValue : a.there.high; });
        if (std::isnan(there)) return without_place({value});
        // How much it changes if the parts change so much
        const auto change = [&](const auto& moves) {
            const double moved = value_with([&](const Near& a) { return a.there.high + moves(a); });
            return std::isnan(moved) ? 0 : moved - there;
        };
        return {.value = value,
                .there = {there},
                .change = Wide{value} - Wide{there},
                .shift = change([](const Near& a) { return a.shift; }),
                .rounding = std::fabs(change([](const Near& a) { return a.rounding; })) +
                            kEpsilon * std::fabs(there)};
    }

    // The result of asin, acos or atan, from radians.
    Near in_unit(const Near& angle) const { return degrees_ ? scaled(angle, kDegrees) : angle; }

    static Near scaled(const Near& a, Wide unit) {
        Near result = product(a, wide_constant(unit));
        result.change_rounding = a.change_rounding;
        return result;
    }

    // An angle as a number of quarter turns and what is left, at most 45 degrees either way. In
    // degrees, that is exact.
    struct Turned {
        double quarters = 0;  // from -3 to 3: four of them are a whole turn
        Wide left;            // in radians
    };
    Turned turned(Wide angle) const {
        const double quarter = degrees_ ? 90 : kHalfPi.high;
        double turns = std::round(angle.high / quarter);
        if (std::fabs(turns) > 1e15) turns = 0;  // sine_cosine() has more digits of π
        const Wide left = angle - Wide{turns} * (degrees_ ? Wide{90} : kHalfPi);
        return {std::fmod(turns, 4), degrees_ ? left * kRadians : left};
    }

    struct Pair {
        Wide sine;
        Wide cosine;
    };
    static Pair sine_and_cosine(const Turned& angle) {
        const SineCosine left = sine_cosine(angle.left);
        const Wide sine = left.sine;
        const Wide cosine = Wide{1} + left.cosine_less_1;
        const double quarters = angle.quarters < 0 ? angle.quarters + 4 : angle.quarters;
        if (quarters == 1) return {cosine, -sine};  // sin(a + 90°) is cos(a)
        if (quarters == 2) return {-sine, -cosine};
        if (quarters == 3) return {-cosine, sine};
        return {sine, cosine};
    }

    Near trigonometric(expr::Builtin id, const Near& a) const {
        const double largest = std::max(std::fabs(a.there.high), std::fabs(a.change.high));
        has_lost_angle_ = has_lost_angle_ || kLastOfWide * largest > 0.1;
        Turned angle = turned(a.there);
        Wide u = a.change;
        double shift = a.shift;
        double rounding = a.rounding;
        if (degrees_) {
            u.high = std::remainder(u.high, 360);  // exactly; in radians it would be rounded
            u = u * kRadians;
            shift *= kRadians.high;
            rounding *= kRadians.high;
        }
        // sin(π) is 0, though the double is only next to π; and so is sin(436085π), where the
        // double can be 10^-10 off. Farther away than 10^13, any x would be next to one of them.
        const double uncertainty = std::fabs(shift) + rounding;
        if (std::fabs(angle.left.high) <= uncertainty && uncertainty <= 0.01) {
            angle.left = {};
            shift = rounding = 0;
        }
        const auto [sine, cosine] = sine_and_cosine(angle);
        // Next to 0, what they differ from `left` and 1 by has all its digits.
        const double size = std::fabs(angle.left.high);
        double sine_rounding = kEpsilon * (size < 0.3 ? size * size * size : size);
        double cosine_rounding = kEpsilon * (size < 0.3 ? size * size : 1);
        if (std::fmod(angle.quarters, 2) != 0) std::swap(sine_rounding, cosine_rounding);

        // sin(a + u) is sin(a) + cos(a) sin(u) + sin(a) (cos(u) - 1).
        const SineCosine more = sine_cosine(u);
        const double at_u = kEpsilon * rounding_at(u.high, kAngleLimit);
        // `first` is multiplied by sin(u) and `second` by cos(u) - 1 for the change.
        const auto rounding_of_change = [&](double first, double first_rounding, double second,
                                            double second_rounding, double change) {
            const double wrong =
                (first_rounding + at_u * std::fabs(first)) * std::fabs(more.sine.high) +
                (second_rounding + at_u * std::fabs(second)) * std::fabs(more.cosine_less_1.high);
            return change == 0 ? 1 : std::min(1.0, wrong / (kEpsilon * std::fabs(change)));
        };
        const auto near = [&](Wide Pair::* which, Wide there, Wide change, double moved,
                              double rounded) {
            Near result{(there + change).high, there, change, moved, rounded, true};
            // Next to 0, but far from the place, the sum has lost its digits.
            if (std::fabs(result.value) < 1e-3 * std::fabs(there.high)) {
                const Wide value = sine_and_cosine(turned(value_of(a))).*which;
                result.value = value.high;
                result.change = value - there;
                result.only_sum = false;
            }
            return result;
        };
        Near sine_of_a =
            near(&Pair::sine, sine, cosine * more.sine + sine * more.cosine_less_1,
                 cosine.high * shift, std::fabs(cosine.high) * rounding + sine_rounding);
        Near cosine_of_a =
            near(&Pair::cosine, cosine, cosine * more.cosine_less_1 - sine * more.sine,
                 -sine.high * shift, std::fabs(sine.high) * rounding + cosine_rounding);
        sine_of_a.change_rounding = rounding_of_change(cosine.high, cosine_rounding, sine.high,
                                                       sine_rounding, sine_of_a.change.high);
        cosine_of_a.change_rounding = rounding_of_change(sine.high, sine_rounding, cosine.high,
                                                         cosine_rounding, cosine_of_a.change.high);
        if (id == expr::Builtin::Sin) return sine_of_a;
        if (id == expr::Builtin::Cos) return cosine_of_a;
        return quotient(sine_of_a, cosine_of_a);
    }

    bool degrees_;
    Place kind_;
    Changed changed_;
    std::uint32_t size_;  // of what stands for values too small for a double: 0, 1 or 2
    mutable std::uint32_t random_;
    mutable bool was_too_small_ = false;
    mutable bool has_lost_angle_ = false;
};

struct Evaluated {
    Near near;
    bool was_too_small = false;  // a part of the expression, for a double
    bool has_lost_angle = false;
};
Evaluated calculate(const Prepared& prepared, expr::AngleMode angle_mode, double place,
                    double distance, Place kind, Changed changed = Changed::Nothing,
                    std::uint32_t seed = 0) {
    // An end such as sqrt(2)/3 is calculated too, and can be a few digits off.
    const Near x{.value = place + distance,
                 .there = {place},
                 .change = {distance},
                 .shift = kind == Place::Itself ? 0 : 4 * rounding_of(place),
                 .rounding = 0};
    const NearEvaluator evaluator(angle_mode, kind, changed, seed);
    const Near near = evaluator.part(*prepared.expression, x);
    return {near, evaluator.was_too_small(), evaluator.has_lost_angle()};
}

double finite(double y) { return std::isfinite(y) ? y : kNoValue; }

// Whether `value`, which is not 0, is about the same with other last digits, or not. Where there is
// no value with some of them, as for ln(x/x)^2, whose x/x can become less than 1, only the others
// count; or there is none with any: (-1)^acos(x/x) is 1, but (-1)^(10^-15) has no value.
enum class Digits { Known, NotKnown, NoValue };
Digits digits_of(double value, const Prepared& prepared, expr::AngleMode angle_mode, double place,
                 double distance, Place kind) {
    // The cosine of an angle without digits is negative three times in a row one time in eight, and
    // 10^cos(x^2) - 7 is almost the same then.
    std::uint32_t times = 3;
    std::uint32_t without = 0;
    for (std::uint32_t seed = 1; seed <= times; ++seed) {
        const Evaluated other =
            calculate(prepared, angle_mode, place, distance, kind, Changed::LastDigits, seed);
        if (std::isnan(other.near.value)) {
            ++without;
        } else if (std::fabs(other.near.value - value) > 0.1 * std::fabs(value)) {
            return Digits::NotKnown;
        }
        if (other.has_lost_angle) times = 12;
    }
    return without == times ? Digits::NoValue : Digits::Known;
}

}  // namespace

double evaluate_near(const Prepared& prepared, expr::AngleMode angle_mode, double place,
                     double distance, Place kind, TooSmall too_small) {
    const Changed changed = too_small == TooSmall::Zero ? Changed::TooSmallTo0 : Changed::Nothing;
    return finite(calculate(prepared, angle_mode, place, distance, kind, changed).near.value);
}

bool is_known_near(const Prepared& prepared, expr::AngleMode angle_mode, double place,
                   double distance, Place kind) {
    const double value = evaluate_near(prepared, angle_mode, place, distance, kind);
    if (value == 0 || std::isnan(value)) return false;
    return digits_of(value, prepared, angle_mode, place, distance, kind) != Digits::NotKnown;
}

bool is_too_small_near(const Prepared& prepared, expr::AngleMode angle_mode, double place,
                       double distance) {
    return calculate(prepared, angle_mode, place, distance, Place::Meant).was_too_small;
}

bool has_lost_angle(const Prepared& prepared, expr::AngleMode angle_mode, double place,
                    double distance) {
    return calculate(prepared, angle_mode, place, distance, Place::Meant).has_lost_angle;
}

double evaluate_with_others(const Prepared& prepared, expr::AngleMode angle_mode, double place,
                            double distance, std::uint32_t seed) {
    return finite(
        calculate(prepared, angle_mode, place, distance, Place::Meant, Changed::TooSmall, seed)
            .near.value);
}

std::optional<bool> is_zero_at(const Prepared& prepared, expr::AngleMode angle_mode, double x) {
    const Evaluated at = calculate(prepared, angle_mode, x, 0, Place::Itself);
    if (!std::isfinite(at.near.value) || at.was_too_small) return std::nullopt;
    if (at.near.value == 0) return true;
    const Digits digits = digits_of(at.near.value, prepared, angle_mode, x, 0, Place::Itself);
    if (digits == Digits::NoValue) return std::nullopt;
    return digits == Digits::NotKnown;
}

double change_near(const Prepared& prepared, expr::AngleMode angle_mode, double place,
                   double distance, Place kind) {
    const Near result = calculate(prepared, angle_mode, place, distance, kind).near;
    if (!std::isnan(result.rounding)) return finite(result.change.high);
    // Not calculated from the value at the place, as that of e^x where it is too small for a double
    return finite(result.value - evaluate_near(prepared, angle_mode, place, 0, kind));
}

}  // namespace calc::sheet
