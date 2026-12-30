#pragma once

// Only for the files of this library.

#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "calc/sheet/reader.hpp"
#include "calc/sheet/special.hpp"
#include "calc/stats/distribution.hpp"

namespace calc::sheet {

// Lines such as X ~ N(100, 15), which say what is known about a random variable
// (docs/07-mac-app.md, section 3, step 23).

struct RandomLine {
    std::string name{};  // "X", also for x ~ N(100, 15)
    Token typed_name{};
    const DistributionName* distribution = nullptr;
    // The tokens of each of its numbers, with an End behind them.
    std::vector<std::vector<Token>> numbers{};
    bool closed = false;  // whether the ) is there
};

// Reads the tokens of a line, with the End. Nothing if it is another one, such as y ~ m x + b.
std::optional<RandomLine> read_random_line(std::span<const Token> tokens, const Names& names);

// "mean 100, standard deviation 15"
std::string described(const stats::Distribution& distribution);

// What to type for a first probability of X: "P(85 < X < 115)", from one standard deviation below
// the mean to one above it, or "P(4 <= X <= 6)".
std::string first_probability(const stats::Distribution& distribution, std::string_view name);

// From where to where a table of the distribution goes, and in which steps: 0 to 10 in steps of 1
// for B(10, 1/4), and 55 to 145 in steps of 7.5 for N(100, 15).
struct TableSteps {
    double from = 0;
    double to = 0;
    double step = 1;
};
TableSteps table_steps(const stats::Distribution& distribution);

}  // namespace calc::sheet
