#pragma once

#include <optional>
#include <string_view>
#include <vector>

#include "calc/expr/error.hpp"
#include "calc/expr/evaluator.hpp"
#include "calc/graph/window.hpp"

namespace calc::graph {

// A graph calculates each function for this many x more than one, so one for each pixel across
// the picture (svg.hpp): 601 for a window from -10 to 10.
inline constexpr int kColumns = 600;

struct Point {
    double x = 0;
    double y = 0;

    bool operator==(const Point&) const = default;
};

// The points of a curve that are joined by straight lines.
using Piece = std::vector<Point>;

// One function in a graph (rules G3 and G4 in docs/01-requirements.md, section 3.10).
struct Curve {
    char digit = 0;  // of the function: '1' for Y1
    // What the window shows of it. A new piece starts where the function has no value, such as
    // 1/x for x = 0, and where the curve comes back into the window.
    std::vector<Piece> pieces{};
    // The smallest and the largest value for the x of the graph, also outside of the window.
    // Empty if it has no value for any of them; then `no_value` says why not for the first x.
    struct Values {
        double min = 0;
        double max = 0;
    };
    std::optional<Values> values{};
    std::optional<expr::Error> no_value{};
    // Set if something is wrong with the function itself, as in Column::error (table.hpp).
    // Then there is nothing else.
    std::optional<expr::Error> error{};
};

struct Graph {
    Window window;
    std::vector<Curve> curves;
};

// Calculates the functions with these digits ("12" for Y1 and Y2), which must be defined, in the
// window, which must have no window_problem(). The values are those of a table (make_table), so
// the limits are the same: the result is an error only if it all takes too much to calculate.
//
// Known limit, until step 18: a jump between two x, such as the ones of tan(x), is drawn as a
// line, and sqrt(x-0.01) starts a little to the right of 0.01.
expr::Result<Graph> make_graph(const Window& window, std::string_view digits,
                               const expr::Context& context);

}  // namespace calc::graph
