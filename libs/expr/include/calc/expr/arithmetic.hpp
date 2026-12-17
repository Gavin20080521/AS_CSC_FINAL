#pragma once

#include <span>

#include "calc/expr/ast.hpp"
#include "calc/expr/builtins.hpp"
#include "calc/expr/error.hpp"
#include "calc/expr/trig.hpp"

namespace calc::expr {

// The single steps of a calculation, on numbers that are known already (rules N3-N17 in
// docs/01-requirements.md). The terminal program and the Mac app read what is typed in
// different ways, but both calculate with these, so they give the same results.
//
// A successful result is always a finite number, and never -0.

// `left` and `right` combined by `kind`: Add, Subtract, Multiply, Divide or Power. An error is
// about `whole`, the part of the text with both operands, or about `right_span`, the second one.
Result<double> apply_operator(NodeKind kind, double left, double right, Span whole,
                              Span right_span);

// One argument of a function: its value, and where it is in the text.
struct ArgumentValue {
    double value = 0;
    Span span;
};

// The built-in function `id` of these arguments. There must be as many as it takes
// (BuiltinInfo::arguments). `whole` is the part of the text with the whole call.
Result<double> apply_builtin(Builtin id, std::span<const ArgumentValue> arguments, Span whole,
                             AngleMode angle_mode);

}  // namespace calc::expr
