#include "calc/sheet/expression.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>

#include "calc/sheet/special.hpp"

namespace calc::sheet {
namespace {

void add_name(std::vector<std::string>& names, const std::string& name) {
    if (std::ranges::find(names, name) == names.end()) names.push_back(name);
}
void add_column(std::vector<ColumnCode>& columns, ColumnCode code) {
    if (std::ranges::find(columns, code) == columns.end()) columns.push_back(code);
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
        case Kind::Special:
            if (is_about_random(expression) && !expression.name.empty()) {
                add_name(uses.randoms, expression.name);
            }
            break;
        case Kind::NamedList:
            if (is_column(expression)) {
                add_column(uses.columns, column_code(expression));
            } else {
                add_name(uses.variables, expression.name);
            }
            break;
        case Kind::NamedMatrix:
            add_name(uses.variables, expression.name);
            break;
        case Kind::Integral: {
            uses.integral = true;
            // The x of what is integrated is the integral's own.
            Uses inside;
            add_uses(*expression.parts[0], inside);
            for (const std::string& name : inside.variables) add_name(uses.variables, name);
            for (const std::string& name : inside.functions) add_name(uses.functions, name);
            for (const std::string& name : inside.randoms) add_name(uses.randoms, name);
            for (const ColumnCode code : inside.columns) add_column(uses.columns, code);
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

ExpressionPtr degrees_in_radians(const ExpressionPtr& u) {
    const expr::BuiltinInfo* const pi = expr::find_builtin("pi");
    const auto half_turn = std::make_shared<const Expression>(
        Expression{.kind = Kind::Constant, .value = pi->value, .builtin = pi});
    const auto product = std::make_shared<const Expression>(
        Expression{.kind = Kind::Multiply, .parts = {u, half_turn}});
    const auto below = std::make_shared<const Expression>(Expression{.value = 180, .name = "180"});
    return std::make_shared<const Expression>(
        Expression{.kind = Kind::Divide, .name = "°", .parts = {product, below}});
}

const Expression* degrees_of(const Expression& expression) {
    const bool degrees = expression.kind == Kind::Divide && !expression.name.empty();
    return degrees ? expression.parts[0]->parts[0].get() : nullptr;
}

bool is_column(const Expression& named_list) { return named_list.value >= 0; }

ColumnCode column_code(const Expression& named_list) {
    const double table = std::floor(named_list.value / kColumnsOfTable);
    return {static_cast<std::size_t>(table),
            static_cast<std::size_t>(named_list.value - table * kColumnsOfTable)};
}

Uses uses_of(const Expression& expression) {
    Uses uses;
    add_uses(expression, uses);
    return uses;
}

const Expression* find_variable(const Expression& expression, std::string_view name) {
    if (expression.kind == Kind::Variable && expression.name == name) return &expression;
    for (const ExpressionPtr& part : expression.parts) {
        if (const Expression* const found = find_variable(*part, name)) return found;
    }
    return nullptr;
}

std::string special_text(const Expression& special, std::string (*text_of)(const Expression&)) {
    std::string text = std::string(special.special->name) + "(";
    for (const WrittenPart& piece : written_parts(special)) {
        if (piece.sign == ",") {
            text += ", ";
        } else if (!piece.sign.empty()) {
            text += piece.sign == "≤"   ? " <= "
                    : piece.sign == "≥" ? " >= "
                                        : " " + std::string(piece.sign) + " ";
        } else {
            text += piece.part != nullptr ? text_of(*piece.part) : special.name;
        }
    }
    return text + ")";
}

std::string list_text(const Expression& list, std::string (*text_of)(const Expression&)) {
    const bool rows =
        list.parts.size() > 1 && std::ranges::all_of(list.parts, [](const ExpressionPtr& part) {
            return part->kind == Kind::List;
        });
    std::string text = "[";
    for (const ExpressionPtr& part : list.parts) {
        if (text.size() > 1) text += rows ? "; " : ", ";
        const std::string inside = part->kind == Kind::Dots ? "..." : text_of(*part);
        text += rows ? inside.substr(1, inside.size() - 2) : inside;
    }
    return text + "]";
}

std::string index_text(const Expression& index, std::string (*text_of)(const Expression&)) {
    const Expression& place = *index.parts[1];
    return place.kind == Kind::List ? list_text(place, text_of) : "[" + text_of(place) + "]";
}

std::string to_text(const Expression& expression) {
    if (const Expression* const angle = degrees_of(expression)) return "(" + to_text(*angle) + "°)";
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
        case Kind::Derivative:
            return to_text(*expression.parts[0]) + expression.name;
        case Kind::Special: {
            if (expression.special->id == SpecialId::Factorial) {
                return "(" + to_text(*expression.parts[0]) + "!)";
            }
            return special_text(expression, to_text);
        }
        case Kind::Integral:
            return "∫(" + to_text(*expression.parts[0]) + " d" + expression.name + ", " +
                   to_text(*expression.parts[1]) + ", " + to_text(*expression.parts[2]) + ")";
        case Kind::List:
            return list_text(expression, to_text);
        case Kind::Dots:
            return "...";
        case Kind::Index:
            return to_text(*expression.parts[0]) + index_text(expression, to_text);
        default:
            return expression.name;  // Number, Variable, Parameter and NamedList
    }
}

}  // namespace calc::sheet
