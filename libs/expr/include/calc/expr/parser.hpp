#pragma once

#include <optional>
#include <string_view>

#include "calc/expr/ast.hpp"
#include "calc/expr/error.hpp"
#include "calc/expr/variables.hpp"

namespace calc::expr {

// One whole line of input (rule S8): an expression, and the variable to store its value in
// if the line ends with "->" and a variable, as in "1+2->A".
struct Statement {
    NodePtr expression;
    std::optional<char> store_into;  // the variable after "->", if there is one
};

// Parses one line of input. The line must be a single expression (rule S3), which may be
// followed by "->" and a variable (S8). A letter is a variable only if it is in `variables`,
// the ones that have a value: any other name that is not built in is an error (R7, R11).
// The nesting and operator limits in limits.hpp are enforced.
Result<Statement> parse(std::string_view input, const Variables& variables);

}  // namespace calc::expr
