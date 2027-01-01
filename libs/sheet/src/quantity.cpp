#include "quantity.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <limits>
#include <numeric>
#include <optional>
#include <span>
#include <string_view>

#include "rational.hpp"

namespace calc::sheet {
namespace {

using expr::Wide;

// How much one operation with a Wide can change its last digits, for numbers of size 1.
constexpr double kRounding = 1e-31;

// The numbers of a fraction are not larger than this, so that a sum of two and a double that is one
// of them, but for rounding, fit into 128 bits.
constexpr LongWhole kLongest = static_cast<LongWhole>(1) << 125;
constexpr LongWhole kLeast = -kLongest * 3 - kLongest;  // the one without a positive number

LongWhole size_of(LongWhole a) { return a < 0 ? -a : a; }

// The greatest common divisor of two numbers from 0 on.
LongWhole common_divisor(LongWhole a, LongWhole b) {
    constexpr LongWhole kShort = std::numeric_limits<std::int64_t>::max();
    while (b != 0) {
        if (a <= kShort && b <= kShort) {
            return std::gcd(static_cast<std::int64_t>(a), static_cast<std::int64_t>(b));
        }
        const LongWhole rest = a % b;
        a = b;
        b = rest;
    }
    return a;
}

Wide wide(LongWhole a) {
    const auto high = static_cast<double>(a);
    return {high, static_cast<double>(a - static_cast<LongWhole>(high))};
}

// The decimal that is this double with at most 12 digits, such as 3.14: a number that was typed.
// One that was calculated, such as √2, has more digits.
std::optional<rational::Rational> typed_decimal(double value) {
    constexpr int kMostDigits = 12;
    char text[64];
    const auto [end, error] =
        std::to_chars(text, text + sizeof text, value, std::chars_format::scientific);
    if (error != std::errc{}) return std::nullopt;
    const std::string_view digits(text, static_cast<std::size_t>(end - text));
    int count = 0;
    for (const char byte : digits.substr(0, digits.find('e'))) {
        if (byte >= '0' && byte <= '9') ++count;
    }
    if (count > kMostDigits) return std::nullopt;
    const bool negative = digits.starts_with('-');
    const auto found = rational::exact_number(digits.substr(negative ? 1 : 0));
    return found && negative ? std::optional(rational::negated(*found)) : found;
}

}  // namespace

Quantity::Quantity(const Fraction& exact)
    : exact_(exact),
      value_(exact.below == 1 ? wide(exact.above) : wide(exact.above) / wide(exact.below)) {}

Quantity Quantity::fraction(std::int64_t above, std::int64_t below) {
    return Quantity(*reduced(above, below));
}

Quantity Quantity::of(double value) {
    constexpr std::int64_t kSmall = 1'000'000;
    if (const auto decimal = typed_decimal(value)) return fraction(decimal->above, decimal->below);
    const auto closest = rational::closest_fraction(value);
    if (closest && closest->below <= kSmall && std::abs(closest->above) <= kSmall) {
        return fraction(closest->above, closest->below);
    }
    return {Wide{value}, 4 * std::numeric_limits<double>::epsilon() * std::fabs(value)};
}

bool Quantity::is_zero() const {
    return exact_ ? exact_->above == 0 : std::fabs(value_.high) <= error_;
}

bool Quantity::is_one() const { return exact_ && exact_->above == exact_->below; }

std::optional<ExactNumber> Quantity::shown_fraction() const {
    // As many digits as find_exact() takes
    constexpr LongWhole kLargestAbove = 999'999;
    constexpr LongWhole kLargestBelow = 9'999;
    if (!exact_) return std::nullopt;
    const bool whole = exact_->below == 1;
    if (exact_->below > kLargestBelow) return std::nullopt;
    if (size_of(exact_->above) > (whole ? LongWhole{rational::kLargest} : kLargestAbove)) {
        return std::nullopt;
    }
    return ExactNumber{.whole = static_cast<std::int64_t>(exact_->above),
                       .below = static_cast<std::int64_t>(exact_->below)};
}

std::optional<Quantity::Fraction> Quantity::reduced(LongWhole above, LongWhole below) {
    if (below < 0) {
        above = -above;
        below = -below;
    }
    const LongWhole divisor = common_divisor(size_of(above), below);
    const Fraction found{above / divisor, below / divisor};
    if (size_of(found.above) > kLongest || found.below > kLongest) return std::nullopt;
    return found;
}

std::optional<Quantity::Fraction> Quantity::sum(const Fraction& a, const Fraction& b) {
    const LongWhole divisor = common_divisor(a.below, b.below);
    LongWhole left = 0;
    LongWhole right = 0;
    LongWhole above = 0;
    LongWhole below = 0;
    if (__builtin_mul_overflow(a.above, b.below / divisor, &left) ||
        __builtin_mul_overflow(b.above, a.below / divisor, &right) ||
        __builtin_mul_overflow(a.below, b.below / divisor, &below) ||
        __builtin_add_overflow(left, right, &above) || above == kLeast) {
        return std::nullopt;
    }
    return reduced(above, below);
}

std::optional<Quantity::Fraction> Quantity::product(const Fraction& a, const Fraction& b) {
    // What is above one line and below the other falls out first, so that less overflows.
    const LongWhole first = common_divisor(size_of(a.above), b.below);
    const LongWhole second = common_divisor(size_of(b.above), a.below);
    Fraction found;
    if (__builtin_mul_overflow(a.above / first, b.above / second, &found.above) ||
        __builtin_mul_overflow(a.below / second, b.below / first, &found.below) ||
        found.above > kLongest || found.above < -kLongest || found.below > kLongest) {
        return std::nullopt;
    }
    return found;
}

Quantity Quantity::operator-() const {
    if (exact_) return Quantity(Fraction{-exact_->above, exact_->below});
    return {-value_, error_};
}

Quantity operator+(const Quantity& a, const Quantity& b) {
    if (a.exact_ && b.exact_) {
        if (const auto exact = Quantity::sum(*a.exact_, *b.exact_)) return Quantity(*exact);
    }
    return {
        a.value_ + b.value_,
        a.error_ + b.error_ + kRounding * (std::fabs(a.value_.high) + std::fabs(b.value_.high))};
}

Quantity operator-(const Quantity& a, const Quantity& b) { return a + -b; }

Quantity operator*(const Quantity& a, const Quantity& b) {
    if (a.exact_ && b.exact_) {
        if (const auto exact = Quantity::product(*a.exact_, *b.exact_)) return Quantity(*exact);
    }
    // 0 times √2 is 0.
    if ((a.exact_ && a.exact_->above == 0) || (b.exact_ && b.exact_->above == 0)) return {};
    const double size_a = std::fabs(a.value_.high);
    const double size_b = std::fabs(b.value_.high);
    return {a.value_ * b.value_, size_a * b.error_ + size_b * a.error_ + a.error_ * b.error_ +
                                     kRounding * size_a * size_b};
}

Quantity operator/(const Quantity& a, const Quantity& b) {
    if (a.exact_ && b.exact_) {
        const Quantity::Fraction& below = *b.exact_;
        const Quantity::Fraction inverse = below.above < 0
                                               ? Quantity::Fraction{-below.below, -below.above}
                                               : Quantity::Fraction{below.below, below.above};
        if (const auto exact = Quantity::product(*a.exact_, inverse)) return Quantity(*exact);
    }
    if (a.exact_ && a.exact_->above == 0) return {};
    const Wide value = a.value_ / b.value_;
    const double size = std::fabs(value.high);
    return {value, (a.error_ + size * b.error_) / (std::fabs(b.value_.high) - b.error_) +
                       kRounding * size};
}

Quantity power(Quantity a, std::uint64_t n) {
    Quantity result(1);
    for (; n > 0; n >>= 1) {
        if ((n & 1) != 0) result = result * a;
        if (n > 1) a = a * a;
    }
    return result;
}

bool are_accurate(std::span<const Quantity> numbers) {
    constexpr double kLastDigit = 5e-11;
    constexpr double kNothing = 1e-12;
    double largest = 0;
    for (const Quantity& number : numbers) largest = std::max(largest, std::fabs(number.value()));
    return std::ranges::all_of(numbers, [largest](const Quantity& number) {
        if (number.is_exact()) return std::isfinite(number.value());
        const double limit =
            number.is_zero() ? kNothing * largest : kLastDigit * std::fabs(number.value());
        return std::isfinite(number.value()) && number.error() <= limit;
    });
}

}  // namespace calc::sheet
