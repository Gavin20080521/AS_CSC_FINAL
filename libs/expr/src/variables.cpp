#include "calc/expr/variables.hpp"

#include <format>

#include "calc/expr/builtins.hpp"

namespace calc::expr {
namespace {

// The same letter in the other case: 'A' for 'a', 'a' for 'A'.
char other_case(char c) {
    if (c >= 'a' && c <= 'z') return static_cast<char>(c - 'a' + 'A');
    if (c >= 'A' && c <= 'Z') return static_cast<char>(c - 'A' + 'a');
    return c;
}

}  // namespace

bool is_variable_name(std::string_view name) {
    if (name.size() != 1) return false;
    const char c = name.front();
    const bool letter = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
    return letter && find_builtin(name) == nullptr;  // e is the constant
}

std::string unknown_name_message(std::string_view name, std::string_view suggestion) {
    if (suggestion.empty()) return std::format("Unknown name '{}'", name);
    return std::format("Unknown name '{}' (names are case-sensitive: did you mean '{}'?)", name,
                       suggestion);
}

std::string unknown_variable_message(char letter, const Variables& variables) {
    const char other = other_case(letter);
    const std::string suggestion = variables.contains(other) ? std::string(1, other) : "";
    return unknown_name_message(std::string(1, letter), suggestion);
}

}  // namespace calc::expr
