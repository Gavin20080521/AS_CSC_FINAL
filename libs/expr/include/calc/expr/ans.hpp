#pragma once

#include <string>
#include <string_view>

namespace calc::expr {

// Rule S7 in docs/01-requirements.md: a line that starts with one of these operators means
// Ans followed by the line, as on a TI-84, so "*2" is "Ans*2". A minus sign is not one of
// them: "-2" is a negative number (S2).
inline constexpr std::string_view kOperatorsAfterAns = "+*/^";

// True if the first character of `line` that is not a space or a tab is one of
// kOperatorsAfterAns.
bool needs_ans(std::string_view line);

// "Ans" followed by `line` if needs_ans(line), and `line` itself otherwise. The Ans counts
// toward the length limit like the rest of the line.
std::string with_ans(std::string_view line);

}  // namespace calc::expr
