#pragma once

#include <cstddef>
#include <optional>
#include <string_view>
#include <vector>

#include "calc/expr/error.hpp"
#include "calc/expr/evaluator.hpp"

namespace calc::graph {

// How often one table, or one graph, can use functions, counting each one every time it is used,
// also inside other functions (docs/01-requirements.md, section 3.6). One cell alone can use them
// expr::kMaxFunctionCalls times, so without this limit a table could take hours.
inline constexpr std::size_t kMaxTableFunctionCalls = 100000;

// The values of one function in a table, such as the column under Y1 on the TABLE screen of a
// TI-84.
struct Column {
    char digit = 0;  // of the function: '1' for Y1
    // Its value for each x, or why it has none there, such as 1/x for x = 0.
    std::vector<expr::Result<double>> cells{};
    // Set if the function has no value for any x because something is wrong with it: it uses a
    // name that has no value, or itself, or it takes too much to calculate. Then `cells` is
    // empty. The error is the one for the first x where it shows.
    std::optional<expr::Error> error{};
};

struct Table {
    std::vector<double> x;
    std::vector<Column> columns;
};

// Calculates the functions with these digits ("12" for Y1 and Y2), which must be defined, for
// each x. One cell that has no value does not matter to the others. The result is an error only
// if the whole table takes too much to calculate (kMaxTableFunctionCalls).
expr::Result<Table> make_table(std::vector<double> x, std::string_view digits,
                               const expr::Context& context);

}  // namespace calc::graph
