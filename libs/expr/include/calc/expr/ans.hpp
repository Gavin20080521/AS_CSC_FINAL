#pragma once

#include <string>
#include <string_view>

namespace calc::expr {

// Rule S7 in docs/01-requirements.md: a line that starts with one of these operators means
// Ans followed by the line, as on a TI-84, so "*2" is "Ans*2". So does a line that starts
// with the store arrow -> (step 9): "->A" is "Ans->A", which stores the last result. And so
// does a line that starts with > (step 11): ">Frac" is "Ans>Frac", which shows the last
// result as a fraction. A minus sign on its own is not one of them: "-2" is a negative
// number (S2). The symbols × ÷ → and ► count as * / -> and > (step 13), so "×2" is "Ans×2",
// but "−2" is minus 2.
inline constexpr std::string_view kOperatorsAfterAns = "+*/^";

// True if `line`, after any spaces or tabs at its start, starts with one of
// kOperatorsAfterAns, with "->" or with ">", or with the symbol for one of them.
bool needs_ans(std::string_view line);

// "Ans" followed by `line` if needs_ans(line), and `line` itself otherwise. The Ans counts
// toward the length limit like the rest of the line.
std::string with_ans(std::string_view line);

}  // namespace calc::expr
