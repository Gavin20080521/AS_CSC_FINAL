#pragma once

// Only for the files of this library.

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "calc/expr/trig.hpp"
#include "calc/sheet/equation.hpp"
#include "calc/sheet/evaluator.hpp"
#include "calc/stats/distribution.hpp"

namespace calc::sheet {

// P(X < a) = 0.95 says what a is, and P(X < 120) = 0.9 what the s of X ~ N(100, s) is
// (docs/07-mac-app.md, section 3, step 23).

// Both sides are prepared with the letter as their parameter, also where it is in the numbers of
// X's distribution.
struct Condition {
    Prepared left{};
    Prepared right{};
};

// What a letter can be.
struct FoundLetter {
    // Where both sides are the same, sorted. Usually there is one such number.
    std::vector<double> values{};
    // If X is always a whole number, often no k is right. Then the two neighbors between which it
    // would be: 3 and 4 for P(X ≤ k) = 0.9. Sorted, each once.
    std::vector<double> neighbors{};
    std::string problem{};  // why there is neither: "A probability is a number from 0 to 1"
};
FoundLetter find_letter(const Condition& condition, expr::AngleMode angle_mode,
                        const Interval& range, std::string_view letter);

// What a condition says if it is only about one end: P(X < 5) = 0.1, P(X > 9) = 0.3 or
// 1 - P(X ≤ 9) = 0.3, whose end is 9.
struct OneSided {
    double end = 0;
    stats::Parts below{};  // P(X ≤ end), and 1 minus that
};
std::optional<OneSided> one_sided(const Condition& condition, expr::AngleMode angle_mode);

// The two numbers of a distribution for which both are true: m and s of N(m, s), or a and b of
// U(a, b). Nothing if there are none, or if it is another distribution.
std::optional<std::pair<double, double>> two_numbers(stats::DistributionKind kind,
                                                     const OneSided& first, const OneSided& second);

}  // namespace calc::sheet
