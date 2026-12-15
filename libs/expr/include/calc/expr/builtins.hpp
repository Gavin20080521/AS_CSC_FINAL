#pragma once

#include <cstddef>
#include <span>
#include <string_view>

namespace calc::expr {

// The names calc knows: two constants, Ans and the functions (rules R6-R8, R10 and N9-N17 in
// docs/01-requirements.md). Every other letter can be a variable (R11, variables.hpp).
enum class Builtin {
    Pi,
    E,
    Ans,
    Sqrt,
    Cbrt,
    Root,
    Abs,
    Exp,
    Ln,
    Log,
    Sin,
    Cos,
    Tan,
    Asin,
    Acos,
    Atan
};

struct BuiltinInfo {
    Builtin id;
    std::string_view name;     // as it is typed, such as "sqrt"
    std::size_t arguments;     // 0 for a constant and Ans; a function takes exactly this many
    std::string_view example;  // a correct use, for error messages, such as "sqrt(2)"
    double value;              // the value of a constant; 0 for Ans and the functions
};

// Every built-in name, in no particular order.
std::span<const BuiltinInfo> builtins();

// The built-in named exactly `name`, or nullptr if there is none. The symbols π and √ name
// pi and sqrt (R1, step 13).
const BuiltinInfo* find_builtin(std::string_view name);

// The built-in with the longest name that `text` starts with, with the same upper and lower
// case, or nullptr. The lexer uses it to split a run of letters (R6): "pie" starts with pi,
// and "exp(1)" starts with exp (longer than e).
const BuiltinInfo* longest_builtin_prefix(std::string_view text);

// The built-in whose name is `name` when upper and lower case are not told apart, such as pi
// for "PI", or nullptr. Error messages use it to suggest the right name (R7).
const BuiltinInfo* find_builtin_ignoring_case(std::string_view name);

}  // namespace calc::expr
