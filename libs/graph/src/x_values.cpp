#include "calc/graph/x_values.hpp"

#include <algorithm>
#include <cmath>
#include <format>
#include <numbers>

#include "calc/expr/fraction.hpp"

namespace calc::graph {
namespace {

// 10^exponent, exact for an exponent from 0 to 22: those powers of ten fit in a double.
double power_of_ten(int exponent) {
    double power = 1;
    for (int i = 0; i < exponent; ++i) power *= 10;
    return power;
}

// The x values of a table as (from + i * step) / divisor * unit, where `from`, `step` and
// `divisor` are integers. Integers have no rounding errors in a double up to 2^53, so i steps
// are exact, however large i is, and only the division rounds.
struct Grid {
    double from = 0;
    double step = 0;
    double divisor = 1;
    double unit = 1;  // 1, or pi

    double x(double i) const { return (from + i * step) / divisor * unit; }
    // How many steps it takes to `to`: the i for which x(i) is `to`.
    double steps_to(double to) const { return (to / unit * divisor - from) / step; }
    // Whether the integers stay below 2^53 (about 9.007e15) for so many steps.
    bool is_exact(double steps) const { return std::fabs(from) + steps * std::fabs(step) <= 9e15; }
};

// A decimal with at most 15 digits: units / 10^places. -0.35 is -35 and 2.
struct Decimal {
    double units = 0;
    int places = 0;
};

// `value` as such a decimal, if it is the double nearest to one: 0.1 is, 1/3 and pi/6 are not.
std::optional<Decimal> find_decimal(double value) {
    constexpr int kMaxDigits = 15;
    for (int places = 0; places <= kMaxDigits; ++places) {
        const double units = std::round(value * power_of_ten(places));
        if (std::fabs(units) >= power_of_ten(kMaxDigits)) return std::nullopt;
        if (units / power_of_ten(places) == value) return Decimal{units, places};
    }
    return std::nullopt;
}

// From -0.35 in steps of 0.1: (-35 + i * 10) / 100.
std::optional<Grid> decimal_grid(double from, double step) {
    const std::optional<Decimal> a = find_decimal(from);
    const std::optional<Decimal> b = find_decimal(step);
    if (!a || !b) return std::nullopt;
    const int places = std::max(a->places, b->places);
    return Grid{.from = a->units * power_of_ten(places - a->places),
                .step = b->units * power_of_ten(places - b->places),
                .divisor = power_of_ten(places)};
}

// From -1 in steps of 1/3: (-3 + i) / 3. With pi as the unit, from -pi in steps of pi/6:
// (-6 + i) / 6 * pi.
std::optional<Grid> fraction_grid(double from, double step, double unit) {
    const std::optional<expr::Fraction> a = expr::find_fraction(from / unit);
    const std::optional<expr::Fraction> b = expr::find_fraction(step / unit);
    if (!a || !b) return std::nullopt;
    return Grid{.from = static_cast<double>(a->numerator * b->denominator),
                .step = static_cast<double>(b->numerator * a->denominator),
                .divisor = static_cast<double>(a->denominator * b->denominator),
                .unit = unit};
}

// The grid of a table, or one for more steps than a table has rows.
std::optional<Grid> find_grid(double from, double step, double steps = kMaxRows) {
    for (const std::optional<Grid>& grid : {decimal_grid(from, step), fraction_grid(from, step, 1),
                                            fraction_grid(from, step, std::numbers::pi)}) {
        if (grid && grid->is_exact(steps)) return grid;
    }
    return std::nullopt;
}

}  // namespace

std::expected<std::vector<double>, std::string> x_values(const Range& range, std::size_t max_rows) {
    if (range.step == 0) return std::unexpected("The step cannot be 0");
    const double from = range.from;
    double step = range.step;
    if (range.to) step = *range.to < from ? -std::fabs(step) : std::fabs(step);
    const auto most = static_cast<double>(max_rows);
    const std::optional<Grid> grid = find_grid(from, step, most);

    double last = kDefaultRows - 1;  // how many steps the last row is away from the first one
    bool ends_at_to = false;         // whether `to` is the x of the last row
    if (range.to) {
        // Without a grid, with halves, so that -1e308 to 1e308 does not overflow.
        const double steps =
            grid ? grid->steps_to(*range.to) : (*range.to / 2 - from / 2) / (step / 2);
        // 2.9999999999999996 steps are 3 steps with a rounding error.
        ends_at_to = std::fabs(steps - std::round(steps)) <= 1e-9 * std::max(1.0, steps);
        last = ends_at_to ? std::round(steps) : std::floor(steps);
        if (!(last < most)) {
            return std::unexpected(std::format(
                "Too many rows: a table has at most {} (use a larger step or a shorter range)",
                max_rows));
        }
    }

    std::vector<double> values;
    for (double i = 0; i <= last; ++i) {
        double x = grid ? grid->x(i) : from + i * step;
        if (i == last && ends_at_to) x = *range.to;  // exactly the numbers that were typed
        if (i == 0) x = from;
        if (!std::isfinite(x)) return std::unexpected("The x values become too large");
        values.push_back(x);
    }
    return values;
}

double x_value(double from, double step, double i) {
    if (i == 0) return from;
    const std::optional<Grid> grid = find_grid(from, step, i);
    return grid ? grid->x(i) : from + i * step;
}

std::vector<double> x_values_between(double from, double to, int parts) {
    // First `from` and `to` as integers over one divisor (that is a grid with `to` as its step),
    // then the parts between them: from -1.5 to 2 is -15 and 20 over 10, and in 600 parts it is
    // (-15 * 600 + i * 35) / (10 * 600).
    std::optional<Grid> grid = find_grid(from, to);
    if (grid) {
        grid = Grid{.from = grid->from * parts,
                    .step = grid->step - grid->from,
                    .divisor = grid->divisor * parts,
                    .unit = grid->unit};
        if (!grid->is_exact(kMaxRows)) grid.reset();
    }
    std::vector<double> values;
    for (int i = 0; i <= parts; ++i) {
        const double share = static_cast<double>(i) / parts;
        values.push_back(grid ? grid->x(i) : from * (1 - share) + to * share);
    }
    values.front() = from;  // exactly the numbers that were typed
    values.back() = to;
    return values;
}

}  // namespace calc::graph
