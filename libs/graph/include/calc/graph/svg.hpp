#pragma once

#include <string>
#include <string_view>

#include "calc/expr/functions.hpp"
#include "calc/graph/graph.hpp"

namespace calc::graph {

// A comment near the start of each picture. It tells a picture that calc drew, which calc may
// replace, from any other file (rule G5 in docs/01-requirements.md, section 3.10).
inline constexpr std::string_view kSvgMark = "<!-- Drawn by calc. -->";

// The graph as an SVG picture: a text file that browsers, Word and other programs can show. The
// plot is a square (C1 of step 17), with a grid, numbers at its edges, and the axes where they
// are in the window. Above it is a legend with the definition of each function, from
// `functions`; next to each curve is the function's name.
std::string svg_text(const Graph& graph, const expr::Functions& functions);

}  // namespace calc::graph
