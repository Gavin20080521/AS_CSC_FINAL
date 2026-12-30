#pragma once

#include <cstddef>
#include <expected>
#include <optional>
#include <string>
#include <vector>

#include "calc/sheet/formula.hpp"
#include "calc/sheet/lists.hpp"
#include "calc/stats/summary.hpp"

namespace calc::sheet {

// The lines stats(v), histogram(v, 5) and boxplot(v), where v is a list or a column of a table
// (docs/07-mac-app.md, section 3, step 23).

// One of the numbers of stats(v), or of some chosen cells: x̄, "mean" and 72.91666667.
struct Statistic {
    std::string sign{};   // "n", "x̄", or "" for min and the like
    std::string label{};  // "mean", "SD (sample)", or "" for n
    std::string text{};   // "72.91666667", with "−" for minus; "—" if there is none
    std::string copy{};   // the same as it can be typed, or ""
};
// How many of them are in the first of the two columns that the app shows: n, the mean, the two
// standard deviations and the sum. The others are the smallest number, the quartiles and the
// largest one.
inline constexpr std::size_t kFirstStatistics = 5;

struct LineStatistics {
    std::vector<Statistic> rows{};
    double good_width = 1;  // of the bars of a histogram
    bool of_list = true;    // not for stats(3, 5, 8), which has no [ ]
    // The table that all the numbers come from. Its points on the graph have other axes than a
    // picture of these numbers.
    std::optional<std::size_t> table{};
};

struct LineHistogram {
    stats::Histogram histogram{};
    std::string variable = "x";          // for the range of a bar: "v" in 5 ≤ v < 10
    double count = 0;                    // of all the numbers
    std::optional<std::size_t> table{};  // that they come from
    // What the numbers are, for the graph: v, or v/2. Nothing for [3, 5, 8].
    std::optional<Formula> label{};
};

struct LineBoxPlot {
    stats::BoxPlot box{};
    std::vector<Statistic> rows{};  // min, Q1, median, Q3 and max
    double count = 0;
    std::optional<std::size_t> table{};
    std::optional<Formula> label{};
};

// What such a line shows, or a message why there is nothing to show.
std::expected<LineStatistics, std::string> statistics_of(const ListData& data);
std::expected<LineHistogram, std::string> histogram_of(const ListData& data);
std::expected<LineBoxPlot, std::string> box_plot_of(const ListData& data);

// How many numbers there are, their sum and their mean, for some cells that are chosen in a table.
// Empty if there are none.
std::vector<Statistic> summary_of(const ListData& data);

// "5 ≤ v < 10"
std::string bar_text(const LineHistogram& histogram, std::size_t bar);

}  // namespace calc::sheet
