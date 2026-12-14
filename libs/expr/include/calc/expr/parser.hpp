#pragma once

#include <optional>
#include <string_view>

#include "calc/expr/ast.hpp"
#include "calc/expr/error.hpp"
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
// in is an error (R7, R11). The nesting and operator limits in limits.hpp are enforced.
Result<Statement> parse(std::string_view input, const Variables& variables);

}  // namespace calc::expr
