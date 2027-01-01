#pragma once

// How a line with several equations is written: 2x + y = 5, x - y = 1 (step 23). Only for the code
// of calc_sheet.

#include <cstddef>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

#include "calc/sheet/problem.hpp"
#include "symbols.hpp"

namespace calc::sheet {

// The first comma from token `start` on that is not inside parentheses, or the End.
std::size_t comma_in(std::span<const Token> tokens, std::size_t start);

// What is between two commas of a line: its tokens from `from` up to `to`. If it is an equation,
// `equals` is its =, or else it is `to`.
struct LinePart {
    std::size_t from = 0;
    std::size_t equals = 0;
    std::size_t to = 0;
    bool is_equation() const { return equals < to; }
};

// The parts of a line with more than one equation, as 2x + y = 5, x - y = 1 is. None for other
// lines, and for P(X < 5) = 0.1, P(X > 9) = 0.3, which is about a random variable.
std::vector<LinePart> equations_in(std::span<const Token> tokens);

// Whether they only say what different names are, as a = 2, b = 3 does. But a = 2b, b = a - 1 are
// equations.
bool are_definitions(std::span<const Token> tokens, std::span<const LinePart> equations);

// What to say about { x + y = 5, x − y = 1 }, x + y = 5 and x − y = 1, or x^2 = 2 and x > 0, and
// how `text`, the line with these tokens, is written with commas only. Nothing for other lines.
std::optional<Problem> equations_in_other_signs(std::span<const Token> tokens,
                                                std::string_view text);

// Whether the parts of a line are seen one below the other, as the equations of a system are.
// Behind the comma after 2x + y = 5, that is so before the next = is there. But a range, as in
// 2x + y = 5, x > 0, stays beside its equation.
bool is_in_rows(std::span<const Token> tokens, std::span<const Symbol> symbols);

}  // namespace calc::sheet
