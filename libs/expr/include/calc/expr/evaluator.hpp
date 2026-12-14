#pragma once

#include <optional>
#include <string_view>

#include "calc/expr/ast.hpp"
#include "calc/expr/error.hpp"
#include "calc/expr/trig.hpp"
#include "calc/expr/variables.hpp"

namespace calc::expr {

// What a calculation can use besides its own text. Session keeps these values and fills them
// in; Context{} is how a new session starts: radians, Ans = 0, and no variables.
struct Context {
    AngleMode angle_mode = AngleMode::Radians;  // for sin, cos, tan and their inverses
    double ans = 0;                             // the value of Ans: the last result (R10)
    Variables variables{};                      // the variables that have a value (R11)
};

// Computes the value of a syntax tree. Division by zero, overflow, and values outside a
// function's domain are errors, so a successful result is always a finite number, and never
// -0 (rules N1-N17). The angle mode, Ans and the variables come from `context`, not from
// global settings: the same tree with the same context always gives the same result.
Result<double> evaluate(const Node& node, const Context& context);

// What one line gave: its value, the variable to store it in if "->" and a variable come
// after the expression (S8), and whether the line ends with >Frac (step 11).
struct LineValue {
    double value = 0;
    std::optional<char> store_into;
    bool as_fraction = false;  // show the value as a fraction; the value itself is the same
};

// The whole pipeline for one line: check the length, parse, then evaluate. Nothing is
// stored here: that is up to the caller, which keeps the variables (Session). So is adding
// Ans in front of a line that starts with an operator (S7), see ans.hpp.
Result<LineValue> evaluate_line(std::string_view input, const Context& context);

}  // namespace calc::expr
