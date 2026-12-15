#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "calc/expr/display.hpp"

namespace calc::expr {

// The fractions that >Frac shows (step 11, choices A1 and B1 in docs/05-development-plan.md):
inline constexpr std::int64_t kMaxNumerator = 999'999;  // at most 6 digits
inline constexpr std::int64_t kMaxDenominator = 9'999;  // at most 4 digits
// How close a fraction must be to count: at most this times the value away from it. A double
// holds about 16 significant digits, and a fraction within these limits has at most 10, so
// 14 matching digits leave room for rounding errors and almost no room for a fraction that
// matches by chance (decision D19 in docs/02-architecture.md).
inline constexpr double kFractionTolerance = 1e-14;

// A fraction in lowest terms, such as -5/4. The sign is on the numerator; a whole number has
// the denominator 1.
struct Fraction {
    std::int64_t numerator = 0;
    std::int64_t denominator = 1;

    bool operator==(const Fraction&) const = default;
};

// The fraction with a numerator of at most kMaxNumerator and a denominator of at most
// kMaxDenominator that is within kFractionTolerance * |value| of `value`, if there is one:
// 3/4 for 0.75, 3/10 for 0.1+0.2 (which is 0.30000000000000004), 2/1 for 2 and 0/1 for 0.
// There is never more than one. Empty for pi and sqrt(2), for 1/10007 (the denominator would
// be too big) and for 1000000 (the numerator would be).
std::optional<Fraction> find_fraction(double value);

// "3/4" or "-5/4", or the numerator alone when the denominator is 1: "2", "0".
std::string format_fraction(Fraction fraction);

// What a line that ends with >Frac shows: the fraction that find_fraction finds, the same in
// every display mode; if there is none, the value as format_for_display shows it in `mode`.
std::string format_as_fraction(double value, DisplayMode mode = {});

// True if the last token of `line` is >Frac, written >Frac or ►Frac (step 13): spaces and tabs
// after it do not count. For a line that was calculated, that is exactly when its result is
// shown as a fraction, since >Frac can only be the last thing on a line. :history uses it:
// the history keeps only each line and its value.
bool ends_with_to_fraction(std::string_view line);

}  // namespace calc::expr
