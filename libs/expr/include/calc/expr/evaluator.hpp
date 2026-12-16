#pragma once

#include <cstddef>
#include <optional>
#include <string_view>

#include "calc/expr/ast.hpp"
#include "calc/expr/error.hpp"
#include "calc/expr/functions.hpp"
#include "calc/expr/trig.hpp"
#include "calc/expr/variables.hpp"

namespace calc::expr {

// What a calculation can use besides its own text. Session keeps these values and fills them
// in; Context{} is how a new session starts: radians, Ans = 0, no variables and no functions.
struct Context {
    AngleMode angle_mode = AngleMode::Radians;  // for sin, cos, tan and their inverses
    double ans = 0;                             // the value of Ans: the last result (R10)
    Variables variables{};                      // the variables that have a value (R11)
    Functions functions{};                      // the functions that are defined (R12)
};

// Computes the value of a syntax tree. Division by zero, overflow, and values outside a
// function's domain are errors, so a successful result is always a finite number, and never
// -0 (rules N1-N17). The angle mode, Ans, the variables and the functions come from `context`,
// not from global settings: the same tree with the same context always gives the same result.
//
// Y1(2) is the value of the text of Y1 with 2 for its x (N18). An error in there says in which
// function it is (Error::in_function). A function that uses itself is an error, and so is a
// calculation that uses functions too often (kMaxFunctionCalls), so this always ends soon.
Result<double> evaluate(const Node& node, const Context& context);

// The value of the function `digit` ('1' for Y1) for this `x`, the same as for Y1(2) in a line.
// For tables and graphs, which use a function with many numbers. An error in the text of a
// function says in which one (Error::in_function); the span of any other error means nothing,
// because there is no line. Adds to `function_calls` how many functions this used.
Result<double> evaluate_function(char digit, double x, const Context& context,
                                 std::size_t& function_calls);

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
