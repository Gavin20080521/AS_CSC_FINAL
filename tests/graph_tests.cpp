// Tests for graphs (step 17): the window, the curves in it, and the SVG picture. Rules G2 to G4 in
// docs/01-requirements.md, section 3.10. The commands are in repl_tests.cpp.

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <cstddef>
#include <format>
#include <limits>
#include <numbers>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "calc/expr/error.hpp"
#include "calc/expr/evaluator.hpp"
#include "calc/expr/functions.hpp"
#include "calc/expr/trig.hpp"
#include "calc/graph/graph.hpp"
#include "calc/graph/svg.hpp"
#include "calc/graph/window.hpp"
#include "calc/graph/x_values.hpp"

using namespace calc;
using graph::Curve;
using graph::Graph;
using graph::Piece;
using graph::Point;
using graph::Window;
using graph::x_values_between;

namespace {

constexpr double kPi = std::numbers::pi;

using Definitions = std::vector<std::pair<char, std::string>>;

expr::Context context_with(const Definitions& definitions) {
    expr::Context context;
    for (const auto& [digit, text] : definitions) {
        expr::Result<expr::Function> function = expr::make_function(text);
        INFO("text: " << text);
        REQUIRE(function.has_value());
        context.functions[digit] = std::move(*function);
    }
    return context;
}

Graph graph_of(const Definitions& definitions, const Window& window = {}) {
    const expr::Context context = context_with(definitions);
    std::string digits;
    for (const auto& [digit, text] : definitions) digits += digit;
    expr::Result<Graph> graph = graph::make_graph(window, digits, context);
    if (!graph) FAIL("unexpected error: " << graph.error().message);
    return std::move(*graph);
}

// The curve of Y1 = `text`.
Curve curve_of(const std::string& text, const Window& window = {}) {
    return graph_of({{'1', text}}, window).curves.at(0);
}

std::string svg_of(const Definitions& definitions, const Window& window = {}) {
    return graph::svg_text(graph_of(definitions, window), context_with(definitions).functions);
}

bool contains(const std::string& text, std::string_view part) { return text.contains(part); }

std::size_t count(const std::string& text, std::string_view part) {
    std::size_t found = 0;
    for (std::size_t i = text.find(part); i != std::string::npos; i = text.find(part, i + 1)) {
        ++found;
    }
    return found;
}

// The text between `before` and the next `after`, or "" if it is not there.
std::string between(const std::string& text, std::string_view before, std::string_view after) {
    const std::size_t begin = text.find(before);
    if (begin == std::string::npos) return "";
    const std::size_t start = begin + before.size();
    return text.substr(start, text.find(after, start) - start);
}

}  // namespace

TEST_CASE("Which windows there can be (G2)") {
    CHECK_FALSE(graph::window_problem({}).has_value());  // the standard window
    CHECK(Window{} == Window{-10, 10, -10, 10});
    CHECK_FALSE(graph::window_problem({0, 1e-9, -1e300, 1e300}).has_value());
    CHECK_FALSE(graph::window_problem({1000000, 1000001, 5, 6}).has_value());

    CHECK(graph::window_problem({5, -5, 0, 1}) == "x must go from a smaller to a larger number");
    CHECK(graph::window_problem({5, 5, 0, 1}) == "x must go from a smaller to a larger number");
    CHECK(graph::window_problem({0, 1, 3, 2}) == "y must go from a smaller to a larger number");
    CHECK(graph::window_problem({-1e308, 1e308, 0, 1}) == "The numbers for x are too far apart");
    CHECK(graph::window_problem({1, 1 + 1e-9, 0, 1}) == "The numbers for x are too close together");
    CHECK(graph::window_problem({0, 1, 0, 1e-310}) == "The numbers for y are too close together");
}

TEST_CASE("The x values of a graph are exact, too (T2)") {
    const std::vector<double> standard = x_values_between(-10, 10, 600);
    REQUIRE(standard.size() == 601);
    CHECK(standard.front() == -10);
    CHECK(standard[300] == 0);
    CHECK(standard[303] == 0.1);
    CHECK(standard.back() == 10);
    // Each one is the double nearest to the exact number, for a window that is not round.
    const std::vector<double> x = x_values_between(-1.23, 4.56, 600);
    for (int i = 0; i <= 600; ++i) {
        REQUIRE(x[static_cast<std::size_t>(i)] == (-123.0 * 600 + i * 579.0) / 60000);
    }
    // In a window of multiples of pi, sin(x) is 0 where it should be, and tan(x) has no value.
    const std::vector<double> turns = x_values_between(-2 * kPi, 2 * kPi, 600);
    for (std::size_t i = 0; i <= 600; i += 150) {
        CHECK(expr::sine(turns[i], expr::AngleMode::Radians) == 0);
    }
    CHECK_FALSE(expr::tangent(turns[375], expr::AngleMode::Radians).has_value());  // pi/2
    // The ends are always the numbers that were typed. (1/13*pi and pi/13 differ in the last
    // digit.)
    CHECK(x_values_between(-kPi / 13, kPi / 13, 600).front() == -kPi / 13);
    CHECK(x_values_between(-kPi / 13, kPi / 13, 600).back() == kPi / 13);
    // Any other window, where there is no exact way.
    const double root = std::sqrt(2.0);
    const std::vector<double> other = x_values_between(-root, 3, 10);
    CHECK(other.front() == -root);
    CHECK(other.back() == 3);
    CHECK(std::is_sorted(other.begin(), other.end()));
    CHECK(x_values_between(-1e308, 1e308, 2) == std::vector<double>{-1e308, 0, 1e308});
}

TEST_CASE("A curve is one piece where the function has a value in the window (G3)") {
    const Curve parabola = curve_of("x^2-2");
    REQUIRE(parabola.pieces.size() == 1);
    const Piece& piece = parabola.pieces[0];
    // Its lowest point is there exactly, and it starts and ends at the edge of the window, where
    // x^2-2 is 10.
    CHECK(std::ranges::find(piece, Point{0, -2}) != piece.end());
    CHECK(std::ranges::min(piece, {}, &Point::y) == Point{0, -2});
    CHECK(piece.front().y == 10);
    CHECK(std::fabs(piece.front().x + std::sqrt(12.0)) < 0.001);
    CHECK(piece.back().y == 10);
    CHECK(std::fabs(piece.back().x - std::sqrt(12.0)) < 0.001);
    REQUIRE(parabola.values.has_value());
    CHECK(parabola.values->min == -2);
    CHECK(parabola.values->max == 98);     // also outside of the window
    const Curve hill = curve_of("2-x^2");  // its largest value is in the middle
    REQUIRE(hill.values.has_value());
    CHECK(hill.values->min == -98);
    CHECK(hill.values->max == 2);

    // sqrt(x) starts at 0: that is one of the x.
    const Curve root = curve_of("sqrt(x)");
    REQUIRE(root.pieces.size() == 1);
    CHECK(root.pieces[0].front() == Point{0, 0});
    CHECK(root.pieces[0].back() == Point{10, std::sqrt(10.0)});
    CHECK(root.pieces[0].size() == 301);
}

TEST_CASE("A curve has a gap where the function has no value (G3)") {
    const Curve curve = curve_of("1/x");
    REQUIRE(curve.pieces.size() == 2);
    // The left piece goes down to the edge, and the right one comes from above.
    CHECK(curve.pieces[0].front() == Point{-10, -0.1});
    CHECK(curve.pieces[0].back().x < 0);
    CHECK(curve.pieces[0].back().y == -10);
    CHECK(curve.pieces[1].front().x > 0);
    CHECK(curve.pieces[1].front().y == 10);
    CHECK(curve.no_value->message == "Division by zero");

    // A point on its own: two equal points, which become a dot.
    const Curve dot = curve_of("sqrt(-x^2)+3");
    CHECK(dot.pieces == std::vector<Piece>{{{0, 3}, {0, 3}}});
    // ... at the first or the last x, too.
    CHECK(curve_of("sqrt(-10-x)").pieces == std::vector<Piece>{{{-10, 0}, {-10, 0}}});
    CHECK(curve_of("sqrt(x-10)").pieces == std::vector<Piece>{{{10, 0}, {10, 0}}});
    CHECK(curve_of("sqrt(-x^2)+30").pieces.empty());  // not if it is outside
}

TEST_CASE("A curve that leaves the window and comes back has more pieces (G3)") {
    const Curve curve = curve_of("x^2-2", {-10, 10, -1, 1});
    REQUIRE(curve.pieces.size() == 2);
    for (const Piece& piece : curve.pieces) {
        for (const Point& point : piece) CHECK((-1 <= point.y && point.y <= 1));
    }
    CHECK(curve.pieces[0].front().y == 1);
    CHECK(curve.pieces[0].back().y == -1);
    CHECK(curve.pieces[1].front().y == -1);
    CHECK(curve.pieces[1].back().y == 1);
    // So steep that it crosses the window between two x: the part inside is there all the same.
    const Curve steep = curve_of("1000x+517");
    REQUIRE(steep.pieces.size() == 1);
    REQUIRE(steep.pieces[0].size() == 2);
    CHECK(steep.pieces[0][0].y == -10);
    CHECK(std::fabs(steep.pieces[0][0].x + 0.527) < 1e-9);
    CHECK(steep.pieces[0][1].y == 10);
    CHECK(std::fabs(steep.pieces[0][1].x + 0.507) < 1e-9);
    // The same from the smallest to the largest number: their difference is too large for a double.
    const Curve jump = curve_of("abs(x-0.01)/(x-0.01)*1.7e308");
    REQUIRE(jump.pieces.size() == 1);
    CHECK(std::fabs(jump.pieces[0][0].x - 1.0 / 60) < 1e-9);  // half way between 0 and 1/30
    CHECK(std::fabs(jump.pieces[0][1].x - 1.0 / 60) < 1e-9);
}

TEST_CASE("Functions that the window does not show, and functions with a mistake (G4)") {
    const Curve above = curve_of("50+x");
    CHECK(above.pieces.empty());
    REQUIRE(above.values.has_value());
    CHECK(above.values->min == 40);
    CHECK(above.values->max == 60);

    const Curve nothing = curve_of("sqrt(-1-x^2)");
    CHECK(nothing.pieces.empty());
    CHECK_FALSE(nothing.values.has_value());
    REQUIRE(nothing.no_value.has_value());
    CHECK(nothing.no_value->message == "A negative number has no real square root");

    const Graph graph = graph_of({{'1', "x"}, {'4', "Y4(x)+1"}, {'7', "A*x"}});
    REQUIRE(graph.curves.size() == 3);
    CHECK(graph.curves[0].pieces.size() == 1);
    CHECK(graph.curves[1].error->message == "Circular reference: Y4 uses itself");
    CHECK(graph.curves[1].pieces.empty());
    CHECK(graph.curves[2].error->message == "Unknown name 'A'");

    // The limit of a table: 601 x, so 167 functions for each are too many.
    std::string many = "Y1";
    for (int i = 1; i < 166; ++i) many += "+Y1";
    const expr::Context context = context_with({{'1', "x"}, {'2', many}});
    const expr::Result<Graph> too_much = graph::make_graph({}, "2", context);
    REQUIRE_FALSE(too_much.has_value());
    CHECK(too_much.error().kind == expr::ErrorKind::Limit);
}

TEST_CASE("The picture has every point in its place (G4)") {
    const std::string svg = svg_of({{'1', "x^2-2"}});
    CHECK(
        svg.starts_with("<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"672\" height=\"700\" "));
    CHECK(svg.ends_with("</svg>\n"));
    CHECK(contains(svg.substr(0, 400), graph::kSvgMark));
    // The plot is a square of 600 pixels, from (48, 64) on. So (0, -2) is at 48 + 300 and
    // 64 + 12/20 of 600, and the axes are where x and y are 0.
    const std::string path = between(svg, "<path id=\"Y1\" d=\"", "\"");
    CHECK(path.starts_with("M"));
    CHECK(contains(path, " L348,424 "));
    CHECK(path.ends_with(",64"));  // the upper edge
    CHECK(contains(svg, "<line x1=\"348\" y1=\"64\" x2=\"348\" y2=\"664\" stroke=\"#8a8a8a\""));
    CHECK(contains(svg, "<line x1=\"48\" y1=\"364\" x2=\"648\" y2=\"364\" stroke=\"#8a8a8a\""));
    // The definition, in the legend and for programs that read the picture aloud, and the name
    // next to the curve.
    CHECK(contains(svg, "<title>Y1 = x^2-2; x from −10 to 10, y from −10 to 10</title>"));
    CHECK(contains(svg, ">Y1 = x^2-2</text>"));
    // The name stays inside the plot, although the curve ends at its upper edge, 64.
    CHECK(contains(svg, "y=\"82\" text-anchor=\"end\" font-weight=\"600\""));
    CHECK(contains(svg, ">Y1</text>"));

    // The two pieces of 1/x are one path with two starts.
    CHECK(count(between(svg_of({{'2', "1/x"}}), "<path id=\"Y2\" d=\"", "\""), "M") == 2);
    // A point on its own is a dot.
    CHECK(contains(svg_of({{'1', "sqrt(-x^2)+3"}}), "<circle cx=\"348\" cy=\"274\" r=\"3\""));
    // The axes are only there if they are in the window.
    CHECK(count(svg_of({{'1', "x"}}, {1, 5, 1, 5}), "#8a8a8a") == 0);
    CHECK(count(svg_of({{'1', "x"}}, {0, 5, 1, 5}), "#8a8a8a") == 1);
}

TEST_CASE("The numbers at the edges of a graph are round (G4)") {
    // The numbers under the plot, from left to right.
    const auto numbers = [](const Window& window) {
        const std::string svg = svg_of({{'1', "x"}}, window);
        std::string all;
        for (std::size_t i = svg.find("text-anchor=\"middle\""); i != std::string::npos;
             i = svg.find("text-anchor=\"middle\"", i + 1)) {
            const std::size_t begin = svg.find('>', i) + 1;
            all += svg.substr(begin, svg.find('<', begin) - begin) + " ";
        }
        return all;
    };
    CHECK(numbers({}) == "−10 −8 −6 −4 −2 0 2 4 6 8 10 ");
    CHECK(numbers({0, 1, 0, 1}) == "0 0.1 0.2 0.3 0.4 0.5 0.6 0.7 0.8 0.9 1 ");
    CHECK(numbers({-2 * kPi, 2 * kPi, 0, 1}) == "−6 −4 −2 0 2 4 6 ");
    CHECK(numbers({0, 37, 0, 1}) == "0 5 10 15 20 25 30 35 ");
    CHECK(numbers({-3e-5, 3e-5, 0, 1}) == "−3e−5 −2e−5 −1e−5 0 1e−5 2e−5 3e−5 ");
    CHECK(numbers({1e20, 2e20, 0, 1}) ==
          "1e20 1.1e20 1.2e20 1.3e20 1.4e20 1.5e20 1.6e20 1.7e20 1.8e20 1.9e20 2e20 ");
    // Long ones would run into each other, so only every second one is there.
    CHECK(numbers({123456789, 123456799, 0, 1}) ==
          "123456789 123456791 123456793 123456795 123456797 123456799 ");
    CHECK(contains(svg_of({{'1', "x"}}, {123456789, 123456799, 0, 1}), "width=\"686.2\""));
    // Those on the left need more room: the plot moves to the right.
    CHECK(contains(svg_of({{'1', "x"}}, {0, 1, 0, 1000000}), ">1000000</text>"));
    CHECK(contains(svg_of({{'1', "x"}}, {0, 1, 0, 1000000}), "width=\"693.2\" height=\"700\""));
}

TEST_CASE("Each function has its own color and name in a graph (G4)") {
    // The color belongs to the function, not to its place in this graph.
    const std::string both = svg_of({{'1', "x"}, {'3', "-x"}});
    const std::string third = svg_of({{'3', "-x"}});
    const auto color = [](const std::string& svg, std::string_view id) {
        const std::string path = between(svg, std::format("<path id=\"{}\"", id), "/>");
        return between(path, "stroke=\"", "\"");
    };
    CHECK(color(both, "Y1") == "#257de0");
    CHECK(color(both, "Y3") == "#00b894");
    CHECK(color(third, "Y3") == "#00b894");
    // Y9 and Y0 have the colors of Y1 and Y2 again, with dashes.
    const std::string last = svg_of({{'1', "x"}, {'8', "x/2"}, {'9', "x/3"}, {'0', "x/4"}});
    CHECK(color(last, "Y9") == "#257de0");
    CHECK(color(last, "Y0") == "#f47230");
    CHECK(contains(between(last, "<path id=\"Y9\"", "/>"), "stroke-dasharray"));
    CHECK(contains(between(last, "<path id=\"Y0\"", "/>"), "stroke-dasharray"));
    CHECK_FALSE(contains(between(last, "<path id=\"Y1\"", "/>"), "stroke-dasharray"));
    CHECK_FALSE(contains(between(last, "<path id=\"Y8\"", "/>"), "stroke-dasharray"));

    // Two names at the same place would be on top of each other: the second one moves along its
    // curve.
    const std::string same = svg_of({{'1', "x/2"}, {'2', "x/2"}});
    const auto place = [&same](std::string_view name) {
        const std::size_t end = same.find(std::format(">{}</text>", name));
        const std::size_t begin = same.rfind("<text ", end);
        return between(same.substr(begin, end - begin), "x=\"", "\"");
    };
    CHECK(place("Y1") == "640");
    CHECK(std::stod(place("Y2")) < 640 - 18);

    // A function with a mistake is not in the picture at all.
    const std::string broken = svg_of({{'1', "x"}, {'7', "A*x"}});
    CHECK_FALSE(contains(broken, "Y7"));
}

TEST_CASE("A long legend takes more lines, and a long definition is cut off (G4)") {
    Definitions definitions;
    for (const char digit : std::string_view("123456"))
        definitions.emplace_back(digit, "sin(x)+cos(x)");
    const std::string svg = svg_of(definitions);
    CHECK(contains(svg, "height=\"724\""));  // one line more than for one function
    CHECK(contains(svg, ">Y6 = sin(x)+cos(x)</text>"));

    std::string longest = "x";
    while (longest.size() < 200) longest += "+π";
    const std::string cut = svg_of({{'1', longest}});
    const std::string title = between(cut, "fill=\"#191919\">", "</text>");
    CHECK(title.starts_with("Y1 = x+π+π"));
    CHECK(title.ends_with("…"));
    CHECK(title.size() < 130);
    // Signs that mean something else in an SVG file. (No function can have them yet.)
    expr::Context context = context_with({{'1', "x"}});
    const expr::Result<Graph> graph = graph::make_graph({}, "1", context);
    REQUIRE(graph.has_value());
    context.functions.at('1').text = "x<2 & x>1";
    CHECK(contains(graph::svg_text(*graph, context.functions), ">Y1 = x&lt;2 &amp; x&gt;1</text>"));
    // A tab in a definition does not get into the picture.
    CHECK(contains(svg_of({{'1', "x\t+1"}}), ">Y1 = x +1</text>"));
}
