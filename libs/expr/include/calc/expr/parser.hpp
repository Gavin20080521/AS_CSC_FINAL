#pragma once

#include <string_view>

#include "calc/expr/ast.hpp"
#include "calc/expr/error.hpp"

namespace calc::expr {

// Parses one line of input into a syntax tree. The whole line must be a single
// expression (rule S3); the nesting and operator limits in limits.hpp are enforced.
Result<NodePtr> parse(std::string_view input);

}  // namespace calc::expr
