#pragma once

#include <optional>
#include <string>

namespace calc::graph {

// The part of the plane that a graph shows, as on the WINDOW screen of a TI-84: x from x_min to
// x_max, and y from y_min to y_max. Window{} is the standard window of a TI-84, from -10 to 10 in
// both directions (rule G2 in docs/01-requirements.md, section 3.10).
struct Window {
    double x_min = -10;
    double x_max = 10;
    double y_min = -10;
    double y_max = 10;

    bool operator==(const Window&) const = default;
};

// Why there cannot be a graph of this window, or nothing if there can: x and y must go from a
// smaller to a larger number, and the two must not be too close together or too far apart.
std::optional<std::string> window_problem(const Window& window);

}  // namespace calc::graph
