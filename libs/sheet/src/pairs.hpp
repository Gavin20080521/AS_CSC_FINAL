#pragma once

#include <optional>
#include <span>
#include <string_view>
#include <vector>

#include "calc/sheet/problem.hpp"
#include "calc/sheet/reader.hpp"

namespace calc::sheet {

// The points that a line says, as (2, 3) and (1, 2), (3, 4) do (docs/07-mac-app.md, section 3,
// step 22): the tokens of the coordinates of each, which end with End, as read_expression() needs
// them.
struct Pair {
    std::vector<Token> x{};
    std::vector<Token> y{};
};

// Why a line cannot be A(1, 2), B(3, 4).
inline constexpr std::string_view kNamedPoint = "A point with a name has a line of its own";

struct Pairs {
    std::vector<Pair> pairs{};  // if there is a problem, those before it
    std::optional<Problem> problem{};
    // (3, 5, 8) is most likely a list: where its numbers are in the line, in bytes.
    std::optional<std::pair<std::size_t, std::size_t>> list{};
};

// Nothing if the tokens, which end with End, are no points: then they are read as an expression. A
// point is something in ( ) with a comma that is inside no other ( ). The end of the line closes a
// ( that is still open.
std::optional<Pairs> read_pairs(std::span<const Token> tokens);

}  // namespace calc::sheet
