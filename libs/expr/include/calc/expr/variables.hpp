#pragma once

#include <map>
#include <string>
#include <string_view>

namespace calc::expr {

// The variables that have a value (rule R11 in docs/01-requirements.md): a letter and its
// number. A and a are different variables. A map keeps them sorted: A to Z, then a to z.
using Variables = std::map<char, double>;

// True if `name` can be a variable: a single letter that is not a built-in name, so any
// letter except e (R6, R8, R11).
bool is_variable_name(std::string_view name);

// The message for a name that means nothing (R7), such as "Unknown name 'junk'". If there is a
// `suggestion`, the same name with the right upper and lower case, the message asks whether
// that was meant: pi for "PI".
std::string unknown_name_message(std::string_view name, std::string_view suggestion = {});

// The same for one letter, a variable without a value. Suggests the letter in the other case
// if that one has a value: A for 'a'.
std::string unknown_variable_message(char letter, const Variables& variables);

}  // namespace calc::expr
