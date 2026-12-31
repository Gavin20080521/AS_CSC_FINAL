#pragma once

#include <cmath>
#include <cstddef>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "calc/expr/trig.hpp"
#include "calc/sheet/evaluator.hpp"
#include "calc/sheet/exact.hpp"

namespace calc::sheet {

// Equations such as x^2 = 2 and sin(x) = 1/2 (docs/07-mac-app.md, section 3, step 20).

// Where solutions may be, as "0 ≤ x ≤ 2pi" after an equation says. An end that is not given is
// infinite.
struct Interval {
    double from = -std::numeric_limits<double>::infinity();
    double to = std::numeric_limits<double>::infinity();
    bool from_included = true;  // ≤, not <
    bool to_included = true;

    bool contains(double x) const {
        return (from_included ? x >= from : x > from) && (to_included ? x <= to : x < to);
    }
    bool bounded() const { return std::isfinite(from) && std::isfinite(to); }
};

// One solution: `value`, or, if `period` is not 0, value + k·period for every whole number k.
struct Solution {
    double value = 0;
    std::optional<ExactNumber> exact{};  // the value, if it was calculated exactly
    double period = 0;
    bool is_rounded = false;  // only the digits that are known: 20.4204 is not 51051/2500 then
};

// A solution that is not a real number (step 23), as those of a polynomial can be.
struct ComplexSolution {
    Complex value{};
    // Its two parts, if they were calculated exactly
    std::optional<ExactNumber> exact_re{};
    std::optional<ExactNumber> exact_im{};
    // The number with the other sign before its i is a solution too: −1 ± 2i. So it is if the
    // numbers of the polynomial are real.
    bool both = false;

    std::size_t count() const { return both ? 2 : 1; }
};

struct Solutions {
    enum class Outcome {
        Found,    // the solutions in `list`, sorted, and in `complex`
        None,     // no solution
        NoReal,   // no real solution: a polynomial whose solutions are all in `complex`
        Every,    // every number is a solution, as for 2(x + 1) = 2x + 2
        TooMany,  // more than kMostSolutions, as for tan(x) = x: it needs a range
        Along,    // every number of a piece is a solution, as for |x| = x: not shown yet
        // There are complex numbers in the equation, and it is no polynomial, as e^(i x) = 1 and
        // |x + 2i| = 3; or it is one, but its solutions cannot be calculated accurately.
        NotSolved,
    };
    Outcome outcome = Outcome::None;
    std::vector<Solution> list{};
    // Those that are not real, in the order of their angles. Only if there is no range: a complex
    // number is not between two others.
    std::vector<ComplexSolution> complex{};
    bool polynomial = false;   // the equation is one
    bool has_complex = false;  // whether `complex` has all that there are
};

// More solutions than this, without a range, are too many. With a range, there can be more of the
// solutions of a periodic equation, whose formula is known.
inline constexpr std::size_t kMostSolutions = 64;

// The solutions of left = right within `range`. Both are prepared with the unknown as their
// parameter. Where a side has no value, there is no solution; why_never_a_value() (evaluator.hpp)
// says so if that is everywhere, as for sqrt(-1) x = 2.
//
// A polynomial (x^3 = 2x) is solved with formulas up to degree 2 and exactly, if its numbers are
// fractions; above that its real solutions are separated by those of its derivative. An equation
// whose unknown is only inside sin, cos and tan of a x + b is periodic: it is solved within one
// period. Others are searched from -1000 to 1000, and farther if nothing is there. Only of a
// polynomial, all complex solutions are found too, and also if its numbers are complex themselves.
Solutions solve(const Prepared& left, const Prepared& right, expr::AngleMode angle_mode,
                const Interval& range);

// For an equation without an unknown, such as 2^10 = 1024 or i^2 = -1, whose sides have values:
// "true", or "false" and those values, as in "false: 1024 ≠ 1000". The sides are equal if they
// differ by less than 10^-14 times the numbers that make them, so sin(π/6) − 1/2 = 0 is true. If
// only the 10 digits that are shown are the same, as for 1/3 = 0.3333333333, it is "true, but for
// rounding".
ShownValue check(const Prepared& left, const Prepared& right, expr::AngleMode angle_mode);

// The rows that show the solutions: "x = −√2 ≈ −1.414213562", or "x = π/6 + 2kπ" and at the end
// "k ∈ ℤ", and "x = −1 ± 2i"; at most kShownSolutions, then "and 5 more". "No solution", "No real
// solution", which those that are not real can follow, and "Every x is a solution" are rows too;
// TooMany has none. Only decimals if `decimal`.
std::vector<ShownValue> solution_rows(const Solutions& solutions, std::string_view unknown,
                                      bool decimal);

inline constexpr std::size_t kShownSolutions = 10;

}  // namespace calc::sheet
