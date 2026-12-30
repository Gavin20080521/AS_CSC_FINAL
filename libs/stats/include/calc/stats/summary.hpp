#pragma once

#include <cstddef>
#include <optional>
#include <span>
#include <vector>

namespace calc::stats {

// What numbers have in common: step 23 of the Mac app (docs/07-mac-app.md, section 3). Each number
// can say how often it is there, its frequency: `counts` is empty, or as long as `numbers`, and
// never negative.

// The numbers added up, and multiplied. The sum has all of its digits: that of ten times 0.1 is 1.
// Infinite if it is too large for a double.
double sum(std::span<const double> numbers, std::span<const double> counts = {});
double product(std::span<const double> numbers);

// How many numbers there are: the sum of the frequencies, if there are some.
double count(std::span<const double> numbers, std::span<const double> counts = {});

// Nothing if there are no numbers.
std::optional<double> mean(std::span<const double> numbers, std::span<const double> counts = {});

// The variance: the mean of the squared distances from the mean. That of a sample divides by n - 1
// instead of n, so there is none for one number. Exactly 0 if all numbers are the same (is_same()).
enum class Of { Population, Sample };
std::optional<double> variance(std::span<const double> numbers, std::span<const double> counts,
                               Of of);

// Whether two numbers differ only in what a double cannot hold, as 0.1 + 0.2 and 0.3 do.
bool is_same(double a, double b);

// The numbers in the middle, as a TI-84 finds them: sorted, the median is the middle one, or the
// mean of the two in the middle. If there is a middle one it is left out, and Q1 and Q3 are the
// medians of the two halves: 2 and 6 for 1 to 7. For a single number, all of them are that.
struct Quartiles {
    double least = 0;
    double lower = 0;  // Q1
    double median = 0;
    double upper = 0;  // Q3
    double greatest = 0;
};
// With frequencies, these are whole numbers. Nothing if there are no numbers.
std::optional<Quartiles> quartiles(std::span<const double> numbers,
                                   std::span<const double> counts = {});

// The numbers that are there most often, from small to large. If each is there equally often, these
// are all of them.
std::vector<double> modes(std::span<const double> numbers, std::span<const double> counts = {});

// ---- Histograms ----

// Bars of the same width, side by side. Bar i goes from (first + i) · width to the next one.
struct Histogram {
    double width = 1;
    double first = 0;  // a whole number
    // How many numbers are in each bar. One on the border of two is in the right one.
    std::vector<double> bars{};
};

// The most bars that a histogram has.
inline constexpr std::size_t kMaxBars = 1000;

// Nothing if there are no numbers, or if there would be too many bars. The width is greater than 0.
std::optional<Histogram> histogram(std::span<const double> numbers, std::span<const double> counts,
                                   double width);

// A width that shows the numbers well: 1, 2 or 5, or one of those times a power of ten. At least 1
// if all of them are whole numbers.
double good_width(std::span<const double> numbers, std::span<const double> counts = {});

// ---- Box plots ----

struct BoxPlot {
    Quartiles quartiles{};  // the box goes from Q1 to Q3
    // Where the lines beside the box end: at the last numbers that are at most 1.5 times the length
    // of the box away from it.
    double from = 0;
    double to = 0;
    std::vector<double> outliers{};  // the others, from small to large, each once
};
std::optional<BoxPlot> box_plot(std::span<const double> numbers,
                                std::span<const double> counts = {});

}  // namespace calc::stats
