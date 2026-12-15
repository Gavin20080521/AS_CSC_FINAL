#pragma once

#include <string>
#include <string_view>

namespace calc::expr {

// Rule S4 (step 13), as on a TI-84: `line` with a ')' added for each '(' that is still open
// at the end of its expression, so "2*(3+4" becomes "2*(3+4)". The expression ends before
// "->" or ">Frac" if the line has one, and otherwise at the end of the line, so "(1/3->A"
// becomes "(1/3)->A". The ')' go right after the expression's last token.
//
// The line comes back unchanged if no '(' is left open, and also if the line is wrong
// anyway, so that calculating it reports what is wrong: if a ')' has no '(' to close (as in
// "1+2)"), if a parenthesis comes after the expression (as in "(1->A)"), or if the lexer
// finds an error. Like the Ans of S7 (ans.hpp), the ')' added count toward the length limit.
std::string close_parentheses(std::string_view line);

}  // namespace calc::expr
