#pragma once

// Exact fractions of whole numbers, which derivatives (derivative.cpp) and polynomial equations
// (equation.cpp) calculate with. Only for the code of calc_sheet.

#include <cmath>
#include <cstdint>
#include <numeric>
#include <optional>
#include <string_view>
#include <utility>

namespace calc::sheet::rational {

// Numbers past this are left as they are written, so that nothing here can overflow.
constexpr std::int64_t kLargest = 1'000'000'000'000'000;  // 10^15

// A fraction of whole numbers, such as the 3 of 3x^2 or the -1/2 of x^(-1/2). The rules of
// differentiation make such numbers; adding them up exactly keeps a 3 from becoming 2.9999999.
struct Rational {
    std::int64_t above = 0;
    std::int64_t below = 1;  // at least 1, in lowest terms
    bool decimal = false;    // from a number such as 2.5, so it is written with a decimal point
};

inline std::optional<std::int64_t> limited(std::int64_t value) {
    if (value > kLargest || value < -kLargest) return std::nullopt;
    return value;
}

inline std::optional<std::int64_t> times(std::int64_t a, std::int64_t b) {
    std::int64_t product = 0;
    if (__builtin_mul_overflow(a, b, &product)) return std::nullopt;
    return limited(product);
}

inline std::optional<Rational> fraction(std::int64_t above, std::int64_t below, bool decimal) {
    if (below == 0) return std::nullopt;
    if (below < 0) {
        above = -above;
        below = -below;
    }
    const std::int64_t divisor = std::gcd(above, below);
    if (!limited(above / divisor) || !limited(below / divisor)) return std::nullopt;
    return Rational{above / divisor, below / divisor, decimal};
}

inline Rational negated(const Rational& a) { return {-a.above, a.below, a.decimal}; }

inline std::optional<Rational> plus(const Rational& a, const Rational& b) {
    const auto left = times(a.above, b.below);
    const auto right = times(b.above, a.below);
    const auto below = times(a.below, b.below);
    if (!left || !right || !below) return std::nullopt;
    return fraction(*left + *right, *below, a.decimal || b.decimal);
}

inline std::optional<Rational> product(const Rational& a, const Rational& b) {
    const auto above = times(a.above, b.above);
    const auto below = times(a.below, b.below);
    if (!above || !below) return std::nullopt;
    return fraction(*above, *below, a.decimal || b.decimal);
}

inline std::optional<Rational> quotient(const Rational& a, const Rational& b) {
    if (b.above == 0) return std::nullopt;
    return product(a, Rational{b.below, b.above, b.decimal});  // fraction() fixes the sign
}

inline std::optional<Rational> power(Rational base, std::int64_t exponent) {
    if (exponent < 0) {
        if (base.above == 0) return std::nullopt;
        const auto inverse = fraction(base.below, base.above, base.decimal);
        if (!inverse) return std::nullopt;
        base = *inverse;
        exponent = -exponent;
    }
    std::optional<Rational> result = Rational{1, 1, base.decimal};
    for (std::int64_t i = 0; i < exponent && result; ++i) result = product(*result, base);
    return result;
}

inline bool is_one(const Rational& a) { return a.above == a.below; }

// The exact value of a number as it was typed: "2.50" is 5/2. Nothing for one that is too large
// or too long for the fractions here, such as 1.5e20.
inline std::optional<Rational> exact_number(std::string_view digits) {
    std::int64_t above = 0;
    int exponent = 0;  // of 10
    bool point = false;
    bool digit = false;
    std::size_t i = 0;
    for (; i < digits.size() && digits[i] != 'e' && digits[i] != 'E'; ++i) {
        if (digits[i] == '.') {
            point = true;
            continue;
        }
        if (digits[i] < '0' || digits[i] > '9') return std::nullopt;
        digit = true;
        const auto shifted = times(above, 10);
        if (!shifted) return std::nullopt;
        above = *shifted + (digits[i] - '0');
        if (point) --exponent;
    }
    if (!digit) return std::nullopt;  // not written as a number
    const bool scientific = i < digits.size();
    if (scientific) {
        std::size_t j = i + 1;
        const bool minus = j < digits.size() && digits[j] == '-';
        if (j < digits.size() && (digits[j] == '-' || digits[j] == '+')) ++j;
        int written = 0;
        for (; j < digits.size(); ++j) {
            if (digits[j] < '0' || digits[j] > '9' || written > 100) return std::nullopt;
            written = written * 10 + (digits[j] - '0');
        }
        exponent += minus ? -written : written;
    }
    std::int64_t below = 1;
    for (; exponent > 0; --exponent) {
        const auto shifted = times(above, 10);
        if (!shifted) return std::nullopt;
        above = *shifted;
    }
    for (; exponent < 0; ++exponent) {
        const auto shifted = times(below, 10);
        if (!shifted) return std::nullopt;
        below = *shifted;
    }
    return fraction(above, below, point || scientific);
}

// The simplest fraction that is `value` with all the digits of a double, if its numbers are small
// enough for the double to say which: 5/443 for 0.011286681715575621. It is a convergent of the
// continued fraction of the value, as those of expr::find_fraction() are.
inline std::optional<Rational> closest_fraction(double value) {
    constexpr std::int64_t kLargestPart = 100'000'000;
    const double target = std::fabs(value);
    std::int64_t above = 1;
    std::int64_t below = 0;
    std::int64_t above_before = 0;
    std::int64_t below_before = 1;
    double rest = target;
    while (rest < static_cast<double>(kLargestPart)) {
        const auto whole = static_cast<std::int64_t>(rest);
        above_before = std::exchange(above, whole * above + above_before);
        below_before = std::exchange(below, whole * below + below_before);
        if (above > kLargestPart || below > kLargestPart) return std::nullopt;
        if (static_cast<double>(above) / static_cast<double>(below) == target) {
            return Rational{value < 0 ? -above : above, below, true};
        }
        rest = 1 / (rest - std::floor(rest));  // infinite after a whole number: the end
    }
    return std::nullopt;
}

// The exact value of a number in an expression. Its digits say it, but those that a derivative has
// written can be rounded, such as the 0.01128668172 of 1/88.6: that is 5/443.
inline std::optional<Rational> exact_number(std::string_view digits, double value) {
    const std::optional<Rational> written = exact_number(digits);
    if (!written ||
        static_cast<double>(written->above) / static_cast<double>(written->below) == value) {
        return written;
    }
    return closest_fraction(value);
}

}  // namespace calc::sheet::rational
