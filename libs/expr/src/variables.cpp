#include "calc/expr/variables.hpp"

#include "calc/expr/builtins.hpp"

namespace calc::expr {

bool is_variable_name(std::string_view name) {
    if (name.size() != 1) return false;
    const char c = name.front();
    const bool letter = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
    return letter && find_builtin(name) == nullptr;  // e is the constant
}

}  // namespace calc::expr
