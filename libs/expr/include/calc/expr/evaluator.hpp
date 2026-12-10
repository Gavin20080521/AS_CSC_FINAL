#pragma once

#include <string_view>

#include "calc/expr/ast.hpp"
#include "calc/expr/error.hpp"
#include "calc/expr/trig.hpp"

namespace calc::expr {

// What a calculation can use besides its own text. Session keeps these values and fills them
// in; Context{} is how a new session starts: radians, and Ans = 0.
struct Context {
    AngleMode angle_mode = AngleMode::Radians;  // for sin, cos, tan and their inverses
    double ans = 0;                             // the value of Ans: the last result (R10)
};

// Computes the value of a syntax tree. Division by zero, overflow, and values outside a
// function's domain are errors, so a successful result is always a finite number, and never
// -0 (rules N1-N17). The angle mode and Ans come from `context`, not from global settings:
// the same tree with the same context always gives the same result.
Result<double> evaluate(const Node& node, const Context& context);

// The whole pipeline for one line: check the length, parse, then evaluate. Adding Ans in
// front of a line that starts with an operator (S7) is up to the caller, see ans.hpp.
Result<double> evaluate_text(std::string_view input, const Context& context);

}  // namespace calc::expr
