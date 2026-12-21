#include "calc/sheet/expression.hpp"

#include <algorithm>
#include <cstddef>

namespace calc::sheet {
namespace {

void add_name(std::vector<std::string>& names, const std::string& name) {
    if (std::ranges::find(names, name) == names.end()) names.push_back(name);
}

void add_uses(const Expression& expression, Uses& uses) {
    switch (expression.kind) {
        case Kind::Variable:
            add_name(uses.variables, expression.name);
            break;
        case Kind::Call:
            add_name(uses.functions, expression.name);
            break;
        case Kind::Parameter:
            uses.parameter = true;
            break;
        case Kind::Ans:
            uses.ans = true;
            break;
        case Kind::Integral: {
            uses.integral = true;
            // The x of what is integrated is the integral's own.
            Uses inside;
            add_uses(*expression.parts[0], inside);
            for (const std::string& name : inside.variables) add_name(uses.variables, name);
            for (const std::string& name : inside.functions) add_name(uses.functions, name);
            uses.ans = uses.ans || inside.ans;
            add_uses(*expression.parts[1], uses);
            add_uses(*expression.parts[2], uses);
            return;
        }
        default:
            break;
    }
    for (const ExpressionPtr& part : expression.parts) add_uses(*part, uses);
}

// The sign of a binary operator, or 0.
char sign_of(Kind kind) {
    switch (kind) {
        case Kind::Add:
            return '+';
        case Kind::Subtract:
            return '-';
        case Kind::Multiply:
            return '*';
        case Kind::Divide:
            return '/';
        case Kind::Power:
            return '^';
        default:
            return 0;
    }
}

}  // namespace

Uses uses_of(const Expression& expression) {
    Uses uses;
    add_uses(expression, uses);
    return uses;
}

std::string to_text(const Expression& expression) {
    if (const char sign = sign_of(expression.kind)) {
        return "(" + to_text(*expression.parts[0]) + " " + sign + " " +
               to_text(*expression.parts[1]) + ")";
    }
    switch (expression.kind) {
        case Kind::Constant:
            return std::string(expression.builtin->name);
        case Kind::Ans:
            return "Ans";
        case Kind::Negate:
            return "(-" + to_text(*expression.parts[0]) + ")";
        case Kind::Builtin:
        case Kind::Call: {
            std::string text = expression.kind == Kind::Call
                                   ? expression.name
                                   : std::string(expression.builtin->name);
            for (std::size_t i = 0; i < expression.parts.size(); ++i) {
                text += (i == 0 ? "(" : ", ") + to_text(*expression.parts[i]);
            }
            return text + ")";
        }
        case Kind::Integral:
            return "∫(" + to_text(*expression.parts[0]) + " d" + expression.name + ", " +
                   to_text(*expression.parts[1]) + ", " + to_text(*expression.parts[2]) + ")";
        default:
            return expression.name;  // Number, Variable and Parameter
    }
}

}  // namespace calc::sheet
