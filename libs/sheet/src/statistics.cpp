#include "calc/sheet/statistics.hpp"

#include <cmath>
#include <format>
#include <string_view>
#include <utility>

#include "calc/expr/display.hpp"
#include "calc/sheet/exact.hpp"

namespace calc::sheet {
namespace {

std::string without_numbers(const ListData& data) {
    return (data.name.empty() ? "This list" : data.name) + " has no numbers";
}

// The digits of a result, with the sign that the app shows for minus.
std::string with_real_minus(const std::string& text) {
    std::string shown;
    for (const char c : text) shown += c == '-' ? std::string("−") : std::string(1, c);
    return shown;
}

// Nothing for `value`: there is none.
Statistic statistic(std::string_view sign, std::string_view label, std::optional<double> value) {
    Statistic row{.sign = std::string(sign), .label = std::string(label), .text = "—"};
    if (value) {
        row.copy = expr::format_for_display(*value == 0 ? 0 : *value);  // never -0
        row.text = with_real_minus(row.copy);
    }
    return row;
}

// The sum of the numbers, and 0 if it is only what their rounding has left over.
double sum_of(const ListData& data) {
    const double sum = stats::sum(data.numbers, data.counts);
    return std::fabs(sum) <= data.rounding ? 0 : sum;
}

// If the numbers and their counts cannot be added up: a double goes up to 10^308.
constexpr std::string_view kTooLarge = "This is too large. Numbers go up to about 1.8·10^308";

}  // namespace

std::vector<Statistic> summary_of(const ListData& data) {
    const double count = stats::count(data.numbers, data.counts);
    if (!(count > 0)) return {};
    std::vector<Statistic> rows{statistic("", "count", count)};
    const double sum = sum_of(data);
    if (!std::isfinite(sum)) return rows;
    rows.push_back(statistic("", "sum", sum));
    rows.push_back(statistic("", "mean", sum == 0 ? 0 : stats::mean(data.numbers, data.counts)));
    return rows;
}

std::expected<LineStatistics, std::string> statistics_of(const ListData& data) {
    const double count = stats::count(data.numbers, data.counts);
    const auto quartiles = stats::quartiles(data.numbers, data.counts);
    if (!(count > 0) || !quartiles) return std::unexpected(without_numbers(data));
    const double sum = sum_of(data);
    const std::optional<double> mean = sum == 0 ? 0 : stats::mean(data.numbers, data.counts);
    const auto deviation = [&data](stats::Of of) -> std::optional<double> {
        const auto variance = stats::variance(data.numbers, data.counts, of);
        return variance ? std::optional(std::sqrt(*variance)) : std::nullopt;
    };
    LineStatistics shown;
    bool too_large = false;
    const auto add = [&](std::string_view sign, std::string_view label,
                         std::optional<double> value) {
        too_large = too_large || (value && !std::isfinite(*value));
        shown.rows.push_back(statistic(sign, label, value));
    };
    add("n", "", count);
    add("x̄", "mean", mean);
    add("s", "SD (sample)", deviation(stats::Of::Sample));
    add("σ", "SD (population)", deviation(stats::Of::Population));
    add("Σx", "sum", sum);
    add("", "min", quartiles->least);
    add("", "Q1", quartiles->lower);
    add("", "median", quartiles->median);
    add("", "Q3", quartiles->upper);
    add("", "max", quartiles->greatest);
    if (too_large) return std::unexpected(std::string(kTooLarge));
    shown.good_width = stats::good_width(data.numbers, data.counts);
    shown.table = data.table;
    return shown;
}

std::expected<LineHistogram, std::string> histogram_of(const ListData& data) {
    const double count = stats::count(data.numbers, data.counts);
    if (!(count > 0)) return std::unexpected(without_numbers(data));
    if (data.width && !(*data.width > 0)) {
        return std::unexpected("The width of the bars has to be greater than 0, but it is " +
                               shown_number(*data.width));
    }
    const double good = stats::good_width(data.numbers, data.counts);
    const auto found = stats::histogram(data.numbers, data.counts, data.width.value_or(good));
    if (!found) {
        return std::unexpected(std::format("There would be more than {} bars. A good width is {}",
                                           stats::kMaxBars, shown_number(good)));
    }
    return LineHistogram{.histogram = *found, .count = count, .table = data.table};
}

std::expected<LineBoxPlot, std::string> box_plot_of(const ListData& data) {
    const auto found = stats::box_plot(data.numbers, data.counts);
    if (!found) return std::unexpected(without_numbers(data));
    const stats::Quartiles& all = found->quartiles;
    return LineBoxPlot{.box = *found,
                       .rows = {statistic("", "min", all.least), statistic("", "Q1", all.lower),
                                statistic("", "median", all.median), statistic("", "Q3", all.upper),
                                statistic("", "max", all.greatest)},
                       .count = stats::count(data.numbers, data.counts),
                       .table = data.table};
}

std::string bar_text(const LineHistogram& histogram, std::size_t bar) {
    const double width = histogram.histogram.width;
    const double place = histogram.histogram.first + static_cast<double>(bar);
    return std::format("{} ≤ {} < {}", shown_number(place * width), histogram.variable,
                       shown_number((place + 1) * width));
}

}  // namespace calc::sheet
