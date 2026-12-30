#include "calc/stats/summary.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

#include "calc/expr/wide.hpp"

namespace calc::stats {
namespace {

using expr::Wide;

// How far two numbers can be apart, as a part of their size, if they only differ in what a double
// cannot hold. A number that somebody types has fewer digits than that.
constexpr double kRounding = 1e-14;

// A number, and how often it is there.
struct Entry {
    double number = 0;
    double count = 1;
};

double count_at(std::span<const double> counts, std::size_t i) {
    return counts.empty() ? 1 : counts[i];
}

// The numbers that are there at least once, from small to large.
std::vector<Entry> sorted(std::span<const double> numbers, std::span<const double> counts) {
    std::vector<Entry> entries;
    entries.reserve(numbers.size());
    for (std::size_t i = 0; i < numbers.size(); ++i) {
        const double count = count_at(counts, i);
        if (count > 0) entries.push_back({numbers[i], count});
    }
    std::ranges::sort(entries, {}, &Entry::number);
    return entries;
}

Wide wide_sum(std::span<const double> numbers, std::span<const double> counts) {
    Wide sum;
    for (std::size_t i = 0; i < numbers.size(); ++i) {
        sum = sum + Wide{numbers[i]} * Wide{count_at(counts, i)};
    }
    return sum;
}

double middle_of(double a, double b) { return (Wide{a / 2} + Wide{b / 2}).high; }

// The numbers of sorted entries by their place: the first one is number 0.
class Places {
  public:
    explicit Places(std::span<const Entry> entries) : entries_(entries) {
        for (const Entry& entry : entries) {
            count_ += entry.count;
            ends_.push_back(count_);
        }
    }

    double count() const { return count_; }

    double at(double place) const {
        const auto end = std::ranges::upper_bound(ends_, place);
        const auto i = static_cast<std::size_t>(end - ends_.begin());
        return entries_[std::min(i, entries_.size() - 1)].number;
    }

    // The median of `count` numbers, of which the first one is in the place `first`.
    double median(double first, double count) const {
        const double after = std::floor(count / 2);
        const double before = std::floor((count - 1) / 2);
        return middle_of(at(first + before), at(first + after));
    }

  private:
    std::span<const Entry> entries_;
    std::vector<double> ends_{};  // the place behind the last one of each entry
    double count_ = 0;
};

std::optional<Quartiles> quartiles_of(const std::vector<Entry>& entries) {
    if (entries.empty()) return std::nullopt;
    const Places places(entries);
    const double count = places.count();
    const double half = std::floor(count / 2);  // without the one in the middle
    const double median = places.median(0, count);
    return Quartiles{.least = entries.front().number,
                     .lower = half > 0 ? places.median(0, half) : median,
                     .median = median,
                     .upper = half > 0 ? places.median(count - half, half) : median,
                     .greatest = entries.back().number};
}

// The bar that a number is in: floor(number / width), but 3 for 0.3 and bars of 0.1, although the
// quotient of the doubles is a little less than 3.
double bar_of(double number, double width) {
    const double quotient = number / width;
    const double nearest = std::round(quotient);
    const double tolerance = kRounding * std::max(1.0, std::fabs(quotient));
    return std::fabs(quotient - nearest) <= tolerance ? nearest : std::floor(quotient);
}

// 1, 2 or 5, or one of those times a power of ten: the one that is nearest to `width`, as a ratio.
double nice_width(double width) {
    const double ten = std::pow(10, std::floor(std::log10(width)));
    const double digits = width / ten;  // from 1 to 10
    const double nice = digits < std::sqrt(2) ? 1 : digits < std::sqrt(10) ? 2 : 5;
    if (digits >= std::sqrt(50)) return 10 * ten;
    return nice * ten;
}

}  // namespace

bool is_same(double a, double b) {
    return std::fabs(a - b) <= kRounding * std::max(std::fabs(a), std::fabs(b));
}

double sum(std::span<const double> numbers, std::span<const double> counts) {
    const Wide exact = wide_sum(numbers, counts);
    if (std::isfinite(exact.high)) return exact.high;
    double rounded = 0;
    for (std::size_t i = 0; i < numbers.size(); ++i) rounded += numbers[i] * count_at(counts, i);
    return rounded;
}

double product(std::span<const double> numbers) {
    Wide exact{1};
    double rounded = 1;
    for (const double number : numbers) {
        exact = exact * Wide{number};
        rounded *= number;
    }
    // Next to 0, the rest that a Wide has is too small for a double.
    return std::isfinite(exact.high) && std::fabs(rounded) > 1e-280 ? exact.high : rounded;
}

double count(std::span<const double> numbers, std::span<const double> counts) {
    return counts.empty() ? static_cast<double>(numbers.size()) : sum(counts);
}

std::optional<double> mean(std::span<const double> numbers, std::span<const double> counts) {
    const double n = count(numbers, counts);
    if (!(n > 0)) return std::nullopt;
    const Wide exact = wide_sum(numbers, counts) / Wide{n};
    if (std::isfinite(exact.high)) return exact.high;
    return sum(numbers, counts) / n;
}

std::optional<double> variance(std::span<const double> numbers, std::span<const double> counts,
                               Of of) {
    const double n = count(numbers, counts);
    const double divisor = of == Of::Sample ? n - 1 : n;
    if (!(n > 0) || !(divisor > 0)) return std::nullopt;
    const std::vector<Entry> entries = sorted(numbers, counts);
    if (is_same(entries.front().number, entries.back().number)) return 0;
    const Wide middle = wide_sum(numbers, counts) / Wide{n};
    Wide squares;
    for (const Entry& entry : entries) {
        const Wide distance = Wide{entry.number} - middle;
        squares = squares + distance * distance * Wide{entry.count};
    }
    const double exact = (squares / Wide{divisor}).high;
    return std::isfinite(exact) ? exact : std::numeric_limits<double>::infinity();
}

std::optional<Quartiles> quartiles(std::span<const double> numbers,
                                   std::span<const double> counts) {
    return quartiles_of(sorted(numbers, counts));
}

std::vector<double> modes(std::span<const double> numbers, std::span<const double> counts) {
    std::vector<Entry> different;
    for (const Entry& entry : sorted(numbers, counts)) {
        if (!different.empty() && is_same(different.back().number, entry.number)) {
            different.back().count += entry.count;
        } else {
            different.push_back(entry);
        }
    }
    std::vector<double> found;
    if (different.empty()) return found;
    const double most = std::ranges::max(different, {}, &Entry::count).count;
    for (const Entry& entry : different) {
        if (entry.count == most) found.push_back(entry.number);
    }
    return found;
}

std::optional<Histogram> histogram(std::span<const double> numbers, std::span<const double> counts,
                                   double width) {
    const std::vector<Entry> entries = sorted(numbers, counts);
    if (entries.empty()) return std::nullopt;
    const double first = bar_of(entries.front().number, width);
    const double last = bar_of(entries.back().number, width);
    if (!(last - first < static_cast<double>(kMaxBars))) return std::nullopt;
    Histogram result{.width = width, .first = first};
    result.bars.resize(static_cast<std::size_t>(last - first) + 1);
    for (const Entry& entry : entries) {
        result.bars[static_cast<std::size_t>(bar_of(entry.number, width) - first)] += entry.count;
    }
    return result;
}

double good_width(std::span<const double> numbers, std::span<const double> counts) {
    constexpr double kFewest = 5;  // bars
    constexpr double kMost = 30;
    const std::vector<Entry> entries = sorted(numbers, counts);
    if (entries.empty()) return 1;
    const double range = entries.back().number - entries.front().number;
    if (!(range > 0) || !std::isfinite(range)) return 1;
    const double bars = std::clamp(2 * std::sqrt(count(numbers, counts)), kFewest, kMost);
    const double width = nice_width(range / bars);
    const bool whole = std::ranges::all_of(
        entries, [](const Entry& entry) { return std::trunc(entry.number) == entry.number; });
    return whole ? std::max(width, 1.0) : width;
}

std::optional<BoxPlot> box_plot(std::span<const double> numbers, std::span<const double> counts) {
    const std::vector<Entry> entries = sorted(numbers, counts);
    const std::optional<Quartiles> middle = quartiles_of(entries);
    if (!middle) return std::nullopt;
    const double most = 1.5 * (middle->upper - middle->lower);
    const double size = std::max(std::fabs(middle->lower), std::fabs(middle->upper));
    BoxPlot plot{.quartiles = *middle, .from = middle->lower, .to = middle->upper};
    for (const Entry& entry : entries) {
        const double number = entry.number;
        // One that is exactly 1.5 boxes away still belongs to the line, also if it is a decimal.
        const double rounding = kRounding * std::max(size, std::fabs(number));
        const bool far =
            middle->lower - number > most + rounding || number - middle->upper > most + rounding;
        if (!far) {
            plot.from = std::min(plot.from, number);
            plot.to = std::max(plot.to, number);
        } else if (plot.outliers.empty() || !is_same(plot.outliers.back(), number)) {
            plot.outliers.push_back(number);
        }
    }
    return plot;
}

}  // namespace calc::stats
