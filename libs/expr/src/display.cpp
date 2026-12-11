#include "calc/expr/display.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>

namespace calc::expr {
namespace {

constexpr int kSignificantDigits = 10;  // the most digits shown in any display mode
// NORMAL writes a number the usual way if the exponent of its first digit, after rounding to
// 10 significant digits, is in this range: from 0.0001 up to 9999999999.
constexpr int kNormalMinExponent = -4;
constexpr int kNormalMaxExponent = 9;

// A number >= 0 as decimal digits, with no floating point involved: digits "12345678" and
// exponent 4 are 1.2345678e4, that is 12345.678. The first digit is at 10^exponent, the next
// one at 10^(exponent-1), and so on. There is no zero at either end; no digits at all is 0.
struct Decimal {
    std::string digits;
    int exponent = 0;

    bool is_zero() const { return digits.empty(); }

    // The digit at 10^place, or '0' outside the digits.
    char digit_at(int place) const {
        const int index = exponent - place;
        if (index < 0 || index >= static_cast<int>(digits.size())) return '0';
        return digits[static_cast<std::size_t>(index)];
    }

    // How many digits after the point it takes to write all the digits: 0 for an integer.
    int decimals_needed() const {
        return std::max(0, static_cast<int>(digits.size()) - 1 - exponent);
    }
};

// The digits of the shortest decimal that reads back as exactly `magnitude` (positive and
// finite): the same digits that format_exact writes to the session file.
Decimal shortest_decimal(double magnitude) {
    // Without a precision, to_chars writes the shortest such text; in scientific format it
    // looks like "1.2345678e+04". 32 characters are more than enough (the longest is 23).
    char buffer[32];
    const std::to_chars_result written =
        std::to_chars(buffer, buffer + sizeof buffer, magnitude, std::chars_format::scientific);
    if (written.ec != std::errc{}) return {};  // not reached for a 32-byte buffer
    const std::string_view text(buffer, written.ptr);
    const std::size_t e = text.find('e');

    Decimal number;
    for (const char c : text.substr(0, e)) {
        if (c != '.') number.digits += c;
    }
    std::string_view exponent = text.substr(e + 1);
    if (exponent.front() == '+') exponent.remove_prefix(1);  // from_chars reads '-' but not '+'
    const std::from_chars_result read =
        std::from_chars(exponent.data(), exponent.data() + exponent.size(), number.exponent);
    if (read.ec != std::errc{}) return {};  // not reached: to_chars wrote the exponent
    while (!number.digits.empty() && number.digits.back() == '0') number.digits.pop_back();
    return number;
}

// Rounds half away from zero (choice A1 of step 10), so that the last digit kept is the one at
// 10^place: rounding 12345.678 at 10^-2 gives 12345.68, and 999.6 at 10^0 gives 1000.
Decimal round_at(Decimal number, int place) {
    const int kept = number.exponent - place + 1;  // the digits from 10^exponent to 10^place
    if (kept >= static_cast<int>(number.digits.size())) return number;  // nothing to round
    if (kept < 0) return {};  // below a tenth of 10^place, so it rounds to 0
    const bool round_up = number.digits[static_cast<std::size_t>(kept)] >= '5';
    number.digits.resize(static_cast<std::size_t>(kept));
    if (round_up) {
        // Add 1 at 10^place: each 9 becomes 0 and carries 1 to the digit before it.
        std::size_t i = number.digits.size();
        while (i > 0 && number.digits[i - 1] == '9') number.digits[--i] = '0';
        if (i > 0) {
            ++number.digits[i - 1];
        } else {  // all nines, or no digit kept: 999.6 becomes 1000, and 0.006 becomes 0.01
            number.digits.insert(number.digits.begin(), '1');
            ++number.exponent;
        }
    }
    while (!number.digits.empty() && number.digits.back() == '0') number.digits.pop_back();
    if (number.is_zero()) return {};
    return number;
}

Decimal round_to_significant(const Decimal& number, int count) {
    return round_at(number, number.exponent - count + 1);
}

// The number written the usual way, with exactly `decimals` digits after the point:
// "12345.68", "0.33", or "100" when `decimals` is 0.
std::string plain_text(const Decimal& number, int decimals) {
    std::string text;
    for (int place = std::max(number.exponent, 0); place >= 0; --place) {
        text += number.digit_at(place);
    }
    if (decimals > 0) {
        text += '.';
        for (int place = -1; place >= -decimals; --place) text += number.digit_at(place);
    }
    return text;
}

// The number as a mantissa times 10^exponent, such as "1.23e4". The mantissa, the number
// divided by 10^exponent, gets `decimals` digits after its point (FIX n), or as many as its
// digits need (FLOAT, when `decimals` is empty).
std::string exponent_text(const Decimal& number, int exponent, std::optional<int> decimals) {
    const Decimal mantissa{number.digits, number.exponent - exponent};
    return std::format("{}e{}", plain_text(mantissa, decimals.value_or(mantissa.decimals_needed())),
                       exponent);
}

// The largest multiple of 3 that is not above `exponent`: 4 gives 3, -1 gives -3, -4 gives -6.
int engineering_exponent(int exponent) { return exponent - ((exponent % 3) + 3) % 3; }

// The digits that are shown, after rounding, and their text without a sign.
struct Shown {
    Decimal digits;
    std::string text;
};

// NORMAL: the number written the usual way, or nothing if it needs scientific notation.
std::optional<Shown> show_normal(const Decimal& exact, std::optional<int> fix) {
    const Decimal ten = round_to_significant(exact, kSignificantDigits);
    if (ten.exponent < kNormalMinExponent || ten.exponent > kNormalMaxExponent) {
        return std::nullopt;
    }
    if (!fix) return Shown{ten, plain_text(ten, ten.decimals_needed())};
    // FIX n: n digits after the point, but at most 10 digits in all. A number whose first
    // digit is at 10^e has e+1 digits before the point (if e >= 0), so 9-e can follow them.
    int decimals = std::min(*fix, kNormalMaxExponent - exact.exponent);
    const Decimal shown = round_at(exact, -decimals);
    if (!shown.is_zero() && shown.exponent > exact.exponent) {
        // Rounding up added a digit before the point (99999999.996 in FIX 2 is 100000000.0).
        // The digits are then a 1 and zeros, so dropping a decimal loses nothing.
        decimals = std::min(*fix, kNormalMaxExponent - shown.exponent);
    }
    return Shown{shown, plain_text(shown, decimals)};
}

// SCI: one digit before the point. FIX n shows n digits after it, so n+1 digits in all.
Shown show_scientific(const Decimal& exact, std::optional<int> fix) {
    const Decimal shown = round_to_significant(exact, fix ? *fix + 1 : kSignificantDigits);
    return {shown, exponent_text(shown, shown.exponent, fix)};
}

// ENG: an exponent that is a multiple of 3, so 1 to 3 digits before the point.
Shown show_engineering(const Decimal& exact, std::optional<int> fix) {
    if (!fix) {
        const Decimal shown = round_to_significant(exact, kSignificantDigits);
        return {shown, exponent_text(shown, engineering_exponent(shown.exponent), std::nullopt)};
    }
    // FIX n: n digits after the point, but at most 10 digits in all. A number whose first
    // digit is at 10^e has e - engineering_exponent(e) + 1 digits before the point.
    int exponent = engineering_exponent(exact.exponent);
    int decimals = std::min(*fix, kSignificantDigits - (exact.exponent - exponent + 1));
    const Decimal shown = round_at(exact, exponent - decimals);
    if (shown.exponent > exact.exponent) {
        // Rounding up reached the next power of ten (999.6 in FIX 0 is 1e3). The digits are
        // then a 1 and zeros, so choosing the exponent and the decimals again loses nothing.
        exponent = engineering_exponent(shown.exponent);
        decimals = std::min(*fix, kSignificantDigits - (shown.exponent - exponent + 1));
    }
    return {shown, exponent_text(shown, exponent, decimals)};
}

}  // namespace

std::string format_for_display(double value, DisplayMode mode) {
    if (!std::isfinite(value)) return std::format("{}", value);  // not reached: rule N1
    // DisplayMode allows FIX 0 to FIX 9 only; anything else would break the 10-digit limit.
    const std::optional<int> fix =
        mode.fix ? std::optional<int>(std::clamp(*mode.fix, 0, kMaxFix)) : std::nullopt;
    if (value == 0) return plain_text({}, fix.value_or(0));  // also -0 (N6): "0", "0.00"

    const Decimal exact = shortest_decimal(std::fabs(value));
    std::optional<Shown> shown;
    if (mode.notation == Notation::Normal) shown = show_normal(exact, fix);
    if (mode.notation == Notation::Engineering) shown = show_engineering(exact, fix);
    if (!shown)
        shown = show_scientific(exact, fix);  // SCI, or NORMAL for a very large or small number

    // A negative number that rounds to 0, such as -0.001 in FIX 2, gets no minus sign (N6).
    if (value < 0 && !shown->digits.is_zero()) return "-" + shown->text;
    return shown->text;
}

}  // namespace calc::expr
