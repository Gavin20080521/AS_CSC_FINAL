#include "calc/graph/window.hpp"

#include <algorithm>
#include <cmath>
#include <format>
#include <string_view>

namespace calc::graph {
namespace {

std::optional<std::string> range_problem(std::string_view name, double min, double max) {
    if (!(min < max)) {
        return std::format("{} must go from a smaller to a larger number", name);
    }
    const double size = max - min;
    const double largest = std::max(std::fabs(min), std::fabs(max));
    if (!std::isfinite(size)) return std::format("The numbers for {} are too far apart", name);
    // The numbers at the edges have at most 10 digits: they would all look the same.
    if (size < 1e-8 * largest || size < 1e-300) {
        return std::format("The numbers for {} are too close together", name);
    }
    return std::nullopt;
}

}  // namespace

std::optional<std::string> window_problem(const Window& window) {
    if (const auto problem = range_problem("x", window.x_min, window.x_max)) return problem;
    return range_problem("y", window.y_min, window.y_max);
}

}  // namespace calc::graph
