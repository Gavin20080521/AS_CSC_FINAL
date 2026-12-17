#include "calc/graph/graph.hpp"

#include <algorithm>
#include <cstddef>
#include <expected>

#include "calc/graph/table.hpp"
#include "calc/graph/x_values.hpp"

namespace calc::graph {
namespace {

// The point where the line from `a` to `b` is at this `y`, which must be between theirs. With
// halves, because b.y - a.y can be too large for a double.
Point point_at(const Point& a, const Point& b, double y) {
    const double part = (y / 2 - a.y / 2) / (b.y / 2 - a.y / 2);
    return {a.x + part * (b.x - a.x), y};
}

// Adds the part of the line from `a` to `b` that has a y from y_min to y_max, if there is one.
// It goes on with the last piece if that ends where the line starts.
void add_line(std::vector<Piece>& pieces, Point a, Point b, const Window& window) {
    if (a.y < window.y_min && b.y < window.y_min) return;
    if (a.y > window.y_max && b.y > window.y_max) return;
    const Point start = a;
    const Point end = b;
    if (start.y < window.y_min) a = point_at(start, end, window.y_min);
    if (start.y > window.y_max) a = point_at(start, end, window.y_max);
    if (end.y < window.y_min) b = point_at(start, end, window.y_min);
    if (end.y > window.y_max) b = point_at(start, end, window.y_max);
    if (pieces.empty() || pieces.back().back() != a) pieces.push_back({a});
    pieces.back().push_back(b);
}

Curve make_curve(const Column& column, const std::vector<double>& x, const Window& window) {
    Curve curve{.digit = column.digit, .error = column.error};
    if (curve.error) return curve;
    const auto has_value = [&column](std::size_t i) {
        return i < column.cells.size() && column.cells[i].has_value();
    };
    for (std::size_t i = 0; i < x.size(); ++i) {
        if (!has_value(i)) {
            if (!curve.no_value) curve.no_value = column.cells[i].error();
            continue;
        }
        const Point point{x[i], *column.cells[i]};
        if (!curve.values) curve.values = Curve::Values{point.y, point.y};
        curve.values->min = std::min(curve.values->min, point.y);
        curve.values->max = std::max(curve.values->max, point.y);
        if (has_value(i + 1)) {
            add_line(curve.pieces, point, {x[i + 1], *column.cells[i + 1]}, window);
        } else if (i == 0 || !has_value(i - 1)) {
            add_line(curve.pieces, point, point, window);  // a point on its own: a dot
        }
    }
    return curve;
}

}  // namespace

expr::Result<Graph> make_graph(const Window& window, std::string_view digits,
                               const expr::Context& context) {
    const expr::Result<Table> table =
        make_table(x_values_between(window.x_min, window.x_max, kColumns), digits, context);
    if (!table) return std::unexpected(table.error());

    Graph graph{window, {}};
    for (const Column& column : table->columns) {
        graph.curves.push_back(make_curve(column, table->x, window));
    }
    return graph;
}

}  // namespace calc::graph
