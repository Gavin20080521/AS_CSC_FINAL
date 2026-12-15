#include "calc/expr/builtins.hpp"

#include <numbers>

#include "calc/expr/lexer.hpp"

namespace calc::expr {
namespace {

// The constants are the doubles nearest to pi and e. Ans is written like a constant, but its
// value is the last result, which the evaluator takes from its Context (R10). The examples
// must be correct calls: a unit test evaluates each of them.
constexpr BuiltinInfo kBuiltins[] = {
    {Builtin::Pi, "pi", 0, "2*pi", std::numbers::pi},
    {Builtin::E, "e", 0, "2*e", std::numbers::e},
    {Builtin::Ans, "Ans", 0, "Ans*2", 0},
    {Builtin::Sqrt, "sqrt", 1, "sqrt(2)", 0},
    {Builtin::Cbrt, "cbrt", 1, "cbrt(-8)", 0},
    {Builtin::Root, "root", 2, "root(8, 3)", 0},
    {Builtin::Abs, "abs", 1, "abs(-2)", 0},
    {Builtin::Exp, "exp", 1, "exp(1)", 0},
    {Builtin::Ln, "ln", 1, "ln(2)", 0},
    {Builtin::Log, "log", 1, "log(100)", 0},
    {Builtin::Sin, "sin", 1, "sin(pi/6)", 0},
    {Builtin::Cos, "cos", 1, "cos(pi/3)", 0},
    {Builtin::Tan, "tan", 1, "tan(pi/4)", 0},
    {Builtin::Asin, "asin", 1, "asin(0.5)", 0},
    {Builtin::Acos, "acos", 1, "acos(0.5)", 0},
    {Builtin::Atan, "atan", 1, "atan(1)", 0},
};

char to_lower(char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; }

bool equal_ignoring_case(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (to_lower(a[i]) != to_lower(b[i])) return false;
    }
    return true;
}

}  // namespace

std::span<const BuiltinInfo> builtins() { return kBuiltins; }

const BuiltinInfo* find_builtin(std::string_view name) {
    // The symbols π and √ are the names pi and sqrt (R1, step 13).
    if (const Symbol* symbol = starting_symbol(name); symbol != nullptr && symbol->text == name) {
        name = symbol->ascii;
    }
    for (const BuiltinInfo& builtin : kBuiltins) {
        if (builtin.name == name) return &builtin;
    }
    return nullptr;
}

const BuiltinInfo* longest_builtin_prefix(std::string_view text) {
    const BuiltinInfo* longest = nullptr;
    for (const BuiltinInfo& builtin : kBuiltins) {
        if (text.starts_with(builtin.name) &&
            (longest == nullptr || builtin.name.size() > longest->name.size())) {
            longest = &builtin;
        }
    }
    return longest;
}

const BuiltinInfo* find_builtin_ignoring_case(std::string_view name) {
    for (const BuiltinInfo& builtin : kBuiltins) {
        if (equal_ignoring_case(builtin.name, name)) return &builtin;
    }
    return nullptr;
}

}  // namespace calc::expr
