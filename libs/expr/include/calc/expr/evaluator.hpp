#pragma once

#include <string_view>

#include "calc/expr/ast.hpp"
#include "calc/expr/error.hpp"

namespace calc::expr {

// Computes the value of a syntax tree. Division by zero, overflow, and values outside a
// function's domain are errors, so a successful result is always a finite number, and never
// -0 (rules N1-N13).
Result<double> evaluate(const Node& node);

// The whole pipeline for one line: check the length, parse, then evaluate.
Result<double> evaluate_text(std::string_view input);

}  // namespace calc::expr
