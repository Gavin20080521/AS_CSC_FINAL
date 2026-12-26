#pragma once

#include <cstddef>
#include <expected>
#include <optional>
#include <string>
#include <vector>

namespace calc::graph {

// Limits from docs/01-requirements.md, section 3.6.
inline constexpr std::size_t kMaxRows = 1000;

// The rows of a table that does not say where it ends: as many as a TI-84 Plus CE shows.
inline constexpr std::size_t kDefaultRows = 11;

// The x of each row of a table: `from`, then `step` further each time, as far as `to`.
struct Range {
    double from = 0;
    std::optional<double> to{};  // empty: kDefaultRows rows
    double step = 1;
};

// The x values of `range`, at most `max_rows`, or why there are none: a step of 0, too many rows.
// With `to`, the rows go from `from` towards `to`, up or down, whatever the sign of `step`.
//
// They are the numbers that a person expects (rule T2 in docs/01-requirements.md, section 3.9).
// from + i * step in doubles often is not: from -0.3 in steps of 0.1, the fourth x would be
// 5.6e-17 and not 0, and 1/x there 1.8e16 instead of an error. So if `from` and `step` are
// decimals with at most 15 digits, each x is the double nearest to the exact decimal; if they are
// fractions such as 1/3, the double nearest to the exact fraction; and if they are fractions of
// pi such as pi/6, the exact fraction times pi, so that sin(x) is 0 where it should be. Only for
// other numbers, such as a step of sqrt(2), is x from + i * step.
std::expected<std::vector<double>, std::string> x_values(const Range& range,
                                                         std::size_t max_rows = kMaxRows);

// The number that is `i` steps of `step` after `from`, calculated in the same way: 0.3 for 3 steps
// of 0.1 after 0. A slider of the Mac app stops at such numbers.
double x_value(double from, double step, double i);

// `parts` + 1 values from `from` to `to`, all equally far apart, for a graph. Calculated in the
// same way: from -10 to 10 in 600 parts, the one in the middle is exactly 0. `parts` is from 1
// to 999, and the result is always finite.
std::vector<double> x_values_between(double from, double to, int parts);

}  // namespace calc::graph
