#pragma once

#include <string_view>

#include "calc/expr/ast.hpp"
#include "calc/expr/error.hpp"
#include "calc/expr/trig.hpp"

namespace calc::expr {

// Computes the value of a syntax tree, with angles in `angle_mode` (for sin, cos, tan and
// their inverses). Division by zero, overflow, and values outside a function's domain are
// errors, so a successful result is always a finite number, and never -0 (rules N1-N17).
// The angle mode is a parameter, not a global setting: the same tree with the same angle
// mode always gives the same result.
Result<double> evaluate(const Node& node, AngleMode angle_mode);

// The whole pipeline for one line: check the length, parse, then evaluate.
Result<double> evaluate_text(std::string_view input, AngleMode angle_mode);

}  // namespace calc::expr
