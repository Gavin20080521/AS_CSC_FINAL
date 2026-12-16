#pragma once

#include <optional>
#include <string_view>

#include "calc/expr/ast.hpp"
#include "calc/expr/error.hpp"
#include "calc/expr/functions.hpp"
#include "calc/expr/variables.hpp"

namespace calc::expr {

// One whole line of input (rule S8): an expression, the variable to store its value in if
// "->" and a variable come after it, as in "1+2->A", and whether the line ends with >Frac
// (step 11), as in "1/3->A>Frac".
struct Statement {
    NodePtr expression;
    std::optional<char> store_into;  // the variable after "->", if there is one
    bool as_fraction = false;        // true if the value is to be shown as a fraction
};

// Parses one line of input. The line must be a single expression (rule S3), which may be
// followed by "->" and a variable (S8), and then by >Frac (step 11). A letter is a variable
// only if it is in `variables`, the ones that have a value: any other name that is not built
// in is an error (R7, R11). So is a function that is not in `functions`, and one without its
// parentheses, such as Y1 alone (R12). The nesting and operator limits in limits.hpp are
// enforced.
Result<Statement> parse(std::string_view input, const Variables& variables,
                        const Functions& functions = {});

// Parses the text of a function (S11), such as "x^2-2" for Y1=x^2-2: a single expression in
// which x and X are the number that the function is used with, and Y1 alone means Y1(x).
// Whether the text is valid depends only on the text: the other variables and the functions
// in it may get a value later, so evaluate() is what finds the ones without one.
Result<NodePtr> parse_function_text(std::string_view text);

// An error if `text` is longer than kMaxInputLength. The two functions above do not check this:
// their callers do, evaluate_line() and make_function().
Result<void> check_length(std::string_view text);

}  // namespace calc::expr
