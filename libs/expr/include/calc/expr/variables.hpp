#pragma once

#include <map>
#include <string_view>

namespace calc::expr {

// The variables that have a value (rule R11 in docs/01-requirements.md): a letter and its
// number. A and a are different variables. A map keeps them sorted: A to Z, then a to z.
using Variables = std::map<char, double>;

// True if `name` can be a variable: a single letter that is not a built-in name, so any
// letter except e (R6, R8, R11).
bool is_variable_name(std::string_view name);

}  // namespace calc::expr
