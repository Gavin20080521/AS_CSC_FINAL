#include "fit_curve.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <format>
#include <memory>
#include <numbers>
#include <optional>
#include <string_view>
#include <utility>

#include "calc/expr/builtins.hpp"
#include "calc/expr/display.hpp"
#include "names.hpp"
#include "root_exponent.hpp"
#include "table_maker.hpp"

namespace calc::sheet {
namespace {

using expr::Builtin;

ExpressionPtr node(Kind kind, std::vector<ExpressionPtr> parts) {
    return std::make_shared<const Expression>(Expression{.kind = kind, .parts = std::move(parts)});
}
ExpressionPtr number(double value, std::string text) {
    return std::make_shared<const Expression>(Expression{.value = value, .name = std::move(text)});
}
ExpressionPtr whole(double value) { return number(value, std::format("{:.0f}", value)); }
ExpressionPtr call(std::string_view function, ExpressionPtr argument) {
    return std::make_shared<const Expression>(Expression{.kind = Kind::Builtin,
                                                         .builtin = expr::find_builtin(function),
                                                         .parts = {std::move(argument)}});
}
ExpressionPtr negated(const ExpressionPtr& e) {
    return e->kind == Kind::Negate ? e->parts[0] : node(Kind::Negate, {e});
}

// How often a name is in the expression.
std::size_t count(const Expression& e, std::string_view name) {
    std::size_t found = e.kind == Kind::Variable && e.name == name ? 1 : 0;
    for (const ExpressionPtr& part : e.parts) found += count(*part, name);
    return found;
}

// The value of a part without names, such as 2 or 1/3.
std::optional<double> constant(const Expression& e) {
    const Uses uses = uses_of(e);
    if (uses.parameter || uses.ans || uses.integral || !uses.variables.empty() ||
        !uses.functions.empty()) {
        return std::nullopt;
    }
    return evaluate(prepare(e, {}), expr::AngleMode::Radians);
}

// ---- The curve ----

// Finds what a column is from an equation that has it once, by undoing one operation after the
// other: from 1/v = a + b/u, first v = 1/(a + b/u).
class Solver {
  public:
    Solver(std::string_view name, expr::AngleMode angle_mode,
           const std::function<Range(const ExpressionPtr&)>& values)
        : name_(name), angle_mode_(angle_mode), values_(&values) {}

    // `side` has the name, and `other` has not. Null if this cannot be solved.
    ExpressionPtr solve(ExpressionPtr side, ExpressionPtr other) {
        while (!(side->kind == Kind::Variable && side->name == name_)) {
            const ExpressionPtr around = side;
            const Expression& e = *around;
            const std::size_t k = !e.parts.empty() && count(*e.parts[0], name_) > 0 ? 0 : 1;
            if (k >= e.parts.size()) return nullptr;
            side = e.parts[k];
            const ExpressionPtr rest = e.parts.size() == 2 ? e.parts[1 - k] : nullptr;
            other = undone(e, k, side, rest, other);
            if (!other) return nullptr;
        }
        return other;
    }

    // Why it could not be solved: the part whose sign changes from point to point, or null.
    const ExpressionPtr& changing() const { return changing_; }

  private:
    // `inside` is part k of `e`, whose value is `other`. Gives what `inside` is.
    ExpressionPtr undone(const Expression& e, std::size_t k, const ExpressionPtr& inside,
                         const ExpressionPtr& rest, const ExpressionPtr& other) {
        switch (e.kind) {
            case Kind::Negate:
                return negated(other);
            case Kind::Add:
                return node(Kind::Subtract, {other, rest});
            case Kind::Subtract:
                return k == 0 ? node(Kind::Add, {other, rest})
                              : node(Kind::Subtract, {rest, other});
            case Kind::Multiply:
                return node(Kind::Divide, {other, rest});
            case Kind::Divide:
                return k == 0 ? node(Kind::Multiply, {other, rest})
                              : node(Kind::Divide, {rest, other});
            case Kind::Power:
                return k == 0 ? without_power(inside, *rest, rest, other) : logarithm(rest, other);
            case Kind::Builtin:
                return k == 0 ? without_function(e, inside, rest, other) : nullptr;
            default:
                return nullptr;
        }
    }

    // The x of base^x = other
    static ExpressionPtr logarithm(const ExpressionPtr& base, const ExpressionPtr& other) {
        const ExpressionPtr above = call("ln", other);
        if (base->kind == Kind::Constant && base->builtin->id == Builtin::E) return above;
        return node(Kind::Divide, {above, call("ln", base)});
    }

    // 1 or -1 if the part is never below 0, or never above it, at the points; or 0.
    int sign_of(const ExpressionPtr& part) {
        const Range range = (*values_)(part);
        if (range.low >= 0) return 1;
        if (range.high <= 0) return -1;
        changing_ = part;
        return 0;
    }

    // The u of u^exponent = other
    ExpressionPtr without_power(const ExpressionPtr& u, const Expression& exponent,
                                const ExpressionPtr& written, ExpressionPtr other) {
        const Expression* const quotient = written_quotient(exponent);
        std::optional<RootExponent> fraction;
        if (quotient != nullptr) {
            const auto above = constant(*quotient->parts[0]);
            const auto below = constant(*quotient->parts[1]);
            if (above && below) {
                fraction = root_exponent(quotient == &exponent ? *above : -*above, *below);
            }
        } else if (const auto value = constant(exponent)) {
            fraction = root_exponent(*value, 1);
        }
        if (!fraction) {  // u^n, which has a value for u > 0
            return node(Kind::Power, {std::move(other), node(Kind::Divide, {whole(1), written})});
        }
        double above = fraction->above;
        if (above < 0) {
            above = -above;
            other = node(Kind::Divide, {whole(1), std::move(other)});
        }
        const bool even = std::fmod(above, 2) == 0;
        const int sign = even ? sign_of(u) : 1;
        if (sign == 0) return nullptr;
        if (std::fmod(fraction->below, 2) == 0) other = only_above_zero(std::move(other));
        const ExpressionPtr root = power(std::move(other), fraction->below, above);
        return sign < 0 ? negated(root) : root;
    }

    // other^(above/below), with the usual signs for square and cube roots
    static ExpressionPtr power(ExpressionPtr other, double above, double below) {
        if (below != 1 && above != 1) {
            return node(Kind::Power,
                        {std::move(other), node(Kind::Divide, {whole(above), whole(below)})});
        }
        if (above != 1) return node(Kind::Power, {std::move(other), whole(above)});
        if (below == 1) return other;
        if (below == 2) return call("sqrt", std::move(other));
        if (below == 3) return call("cbrt", std::move(other));
        return node(Kind::Power, {std::move(other), node(Kind::Divide, {whole(1), whole(below)})});
    }

    // The same number, but no value for one below 0: √u is never -2, so u = (-2)² is wrong.
    static ExpressionPtr only_above_zero(ExpressionPtr e) {
        return node(Kind::Power, {call("sqrt", std::move(e)), whole(2)});
    }

    // The u of function(u) = other
    ExpressionPtr without_function(const Expression& e, const ExpressionPtr& u,
                                   const ExpressionPtr& rest, const ExpressionPtr& other) {
        const double right_angle =
            angle_mode_ == expr::AngleMode::Degrees ? 90 : std::numbers::pi / 2;
        const auto is_between = [&](double low, double high) {
            const Range range = (*values_)(u);
            return range.low >= low && range.high <= high;
        };
        switch (e.builtin->id) {
            case Builtin::Sqrt:
                return node(Kind::Power, {only_above_zero(other), whole(2)});
            case Builtin::Cbrt:
                return node(Kind::Power, {other, whole(3)});
            case Builtin::Root:
                return node(Kind::Power, {other, rest});
            case Builtin::Abs: {
                const int sign = sign_of(u);
                if (sign == 0) return nullptr;
                return sign < 0 ? negated(only_above_zero(other)) : only_above_zero(other);
            }
            case Builtin::Exp:
                return call("ln", other);
            case Builtin::Ln: {
                const expr::BuiltinInfo* const base = expr::find_builtin("e");
                const auto constant = std::make_shared<const Expression>(
                    Expression{.kind = Kind::Constant, .value = base->value, .builtin = base});
                return node(Kind::Power, {constant, other});
            }
            case Builtin::Log:
                return node(Kind::Power, {whole(10), other});
            case Builtin::Sin:
                return is_between(-right_angle, right_angle) ? call("asin", other) : nullptr;
            case Builtin::Cos:
                if (is_between(-2 * right_angle, 0)) return negated(call("acos", other));
                return is_between(0, 2 * right_angle) ? call("acos", other) : nullptr;
            case Builtin::Tan:
                return is_between(-right_angle, right_angle) ? call("atan", other) : nullptr;
            case Builtin::Asin:
                return call("sin", other);
            case Builtin::Acos:
                return call("cos", other);
            case Builtin::Atan:
                return call("tan", other);
            case Builtin::Pi:
            case Builtin::E:
            case Builtin::Ans:
                break;
        }
        return nullptr;
    }

    std::string_view name_;
    expr::AngleMode angle_mode_;
    const std::function<Range(const ExpressionPtr&)>* values_;
    ExpressionPtr changing_{};
};

class CurveFinder {
  public:
    CurveFinder(const FitLine& fit, const TableNames& table,
                const std::vector<ExpressionPtr>& formulas,
                const std::function<Range(const ExpressionPtr&)>& values)
        : fit_(fit), table_(table), formulas_(formulas), values_(values) {}

    FitCurve find() {
        if (!fit_.target) return none(too_many());
        const std::string& name = table_.columns[*fit_.target].name;
        const bool is_there = fit_.left_column == fit_.target;
        const ExpressionPtr right = over_first(fit_.right, is_there ? "" : name);
        if (!right) return none(std::move(problem_));
        if (is_there) return {.expression = right};

        const ExpressionPtr left = over_first(fit_.left, name);
        if (!left) return none(std::move(problem_));
        const std::size_t on_left = count(*left, name);
        const std::size_t on_right = count(*right, name);
        if (on_left + on_right == 1) {
            Solver solver(name, fit_.names.angle_mode, values_);
            const ExpressionPtr found =
                on_left == 1 ? solver.solve(left, right) : solver.solve(right, left);
            if (found) return {.expression = found};
            if (solver.changing()) {
                const ExpressionPtr changing = with_formulas(solver.changing(), fit_.nameless);
                return none(
                    std::format("No curve, because {} is above 0 for some points and "
                                "below 0 for others",
                                text_on_one_row(formula_of(*changing))));
            }
        }
        return none(std::format("No curve, because this cannot be solved for {}",
                                table_.title(*fit_.target)));
    }

  private:
    static FitCurve none(std::string problem) { return {.problem = std::move(problem)}; }

    // Why there is no curve if the formula uses other columns than the first one and one more.
    std::string too_many() const {
        std::vector<std::string> names;
        std::string on_right;
        if (uses_axis()) names.push_back(table_.title(0));
        for (std::size_t c = 1; c < table_.columns.size(); ++c) {
            const std::string& name = table_.columns[c].name;
            const bool right = count(*fit_.right, name) > 0;
            if (!right && count(*fit_.left, name) == 0) continue;
            names.push_back(table_.title(c));
            if (right && on_right.empty()) on_right = names.back();
        }
        if (uses_axis() || names.size() != 2) {
            return std::format("No curve, because the graph cannot show {} together",
                               listed(names));
        }
        return std::format(
            "No curve, because the graph has {} to the right. Right-click {} at the "
            "top of the table to use it as the horizontal axis",
            table_.title(0), on_right.empty() ? names[0] : on_right);
    }
    bool uses_axis() const {
        return uses_of(*fit_.left).parameter || uses_of(*fit_.right).parameter;
    }

    // The expression with only the first column in it, and the one called `kept`: others that are
    // calculated from those have their formulas in it. Null if that is not possible.
    ExpressionPtr over_first(const ExpressionPtr& e, std::string_view kept) {
        if (e->kind == Kind::Variable && e->name != kept) {
            const std::optional<std::size_t> column = table_.find(e->name);
            return column ? formula_over_first(*column, kept) : e;
        }
        std::vector<ExpressionPtr> parts;
        for (const ExpressionPtr& part : e->parts) {
            parts.push_back(over_first(part, kept));
            if (!parts.back()) return nullptr;
        }
        if (parts == e->parts) return e;
        Expression copy = *e;
        copy.parts = std::move(parts);
        return std::make_shared<const Expression>(std::move(copy));
    }

    ExpressionPtr formula_over_first(std::size_t column, std::string_view kept) {
        const std::string& name = table_.columns[column].name;
        if (formulas_[column]) return over_first(formulas_[column], kept);
        // Where the first column is p = 1/u, u is 1/p.
        const ExpressionPtr& first = formulas_[0];
        if (first && count(*first, name) == 1) {
            const auto axis = std::make_shared<const Expression>(
                Expression{.kind = Kind::Parameter, .name = std::string(table_.axis())});
            Solver solver(name, fit_.names.angle_mode, values_);
            if (const ExpressionPtr found = solver.solve(first, axis)) {
                const Uses uses = uses_of(*found);
                const bool alone = std::ranges::none_of(uses.variables, [&](const std::string& v) {
                    return table_.find(v).has_value();
                });
                if (alone) return found;
            }
        }
        problem_ = too_many();
        return nullptr;
    }

    const FitLine& fit_;
    const TableNames& table_;
    const std::vector<ExpressionPtr>& formulas_;
    const std::function<Range(const ExpressionPtr&)>& values_;
    std::string problem_;
};

// ---- With numbers ----

class NumberWriter {
  public:
    NumberWriter(const Values& values, const ColumnPlaces& columns, expr::AngleMode angle_mode,
                 int digits)
        : values_(values), columns_(columns), angle_mode_(angle_mode), digits_(digits) {}

    ExpressionPtr write(const ExpressionPtr& e) const {
        if (!has_names(*e)) return e;
        if (!has_cells(*e)) {
            const std::optional<double> value = value_of(*e);
            return value ? written(*value) : e;
        }
        switch (e->kind) {
            case Kind::Negate:
                return negated(write(e->parts[0]));
            case Kind::Add:
                return sum(write(e->parts[0]), write(e->parts[1]), false);
            case Kind::Subtract:
                return sum(write(e->parts[0]), write(e->parts[1]), true);
            case Kind::Multiply:
                return product(e);
            case Kind::Divide:
                return quotient(write(e->parts[0]), write(e->parts[1]));
            case Kind::Power: {
                const ExpressionPtr exponent = write(e->parts[1]);
                ExpressionPtr base = write(e->parts[0]);
                if (is_number(*base, "1") && has_names(*e->parts[0])) {  // 0.99995^t, and not 1^t
                    const double value = value_of(*e->parts[0]).value_or(1);
                    base = number(value, expr::format_for_display(value));
                }
                return is_number(*exponent, "1") ? base : node(Kind::Power, {base, exponent});
            }
            default: {
                Expression copy = *e;
                for (ExpressionPtr& part : copy.parts) part = write(part);
                return std::make_shared<const Expression>(std::move(copy));
            }
        }
    }

  private:
    bool has_names(const Expression& e) const {
        const bool name = (e.kind == Kind::Variable && !columns_.contains(e.name)) ||
                          (e.kind == Kind::Call && !has_cells(*e.parts[0]));
        return name || std::ranges::any_of(
                           e.parts, [this](const ExpressionPtr& part) { return has_names(*part); });
    }
    bool has_cells(const Expression& e) const {
        const bool cell =
            e.kind == Kind::Parameter || (e.kind == Kind::Variable && columns_.contains(e.name));
        return cell || std::ranges::any_of(
                           e.parts, [this](const ExpressionPtr& part) { return has_cells(*part); });
    }

    std::optional<double> value_of(const Expression& e) const {
        return evaluate(prepare(e, values_), angle_mode_);
    }

    ExpressionPtr written(double value) const {
        const std::string text = text_of(std::fabs(value));
        const ExpressionPtr magnitude = number(std::strtod(text.c_str(), nullptr), text);
        return value < 0 ? negated(magnitude) : magnitude;
    }
    std::string text_of(double size) const {
        if (digits_ == kShownDigits) return expr::format_for_display(size);
        // 12346, and not 12350 or 1.235·10⁴
        const bool is_label = digits_ == kLabelDigits;
        if (is_label && size >= 1000 && size < 1e10) return std::format("{:.0f}", size);
        const std::string text = std::format("{:.{}g}", size, digits_);
        if (is_label) return expr::format_for_display(std::strtod(text.c_str(), nullptr));
        const std::size_t e = text.find('e');
        if (e == text.npos) return text;
        return std::format("{}e{}", text.substr(0, e), std::stoi(text.substr(e + 1)));
    }

    static bool is_number(const Expression& e, std::string_view text) {
        return e.kind == Kind::Number && e.name == text;
    }

    static ExpressionPtr sum(const ExpressionPtr& a, ExpressionPtr b, bool minus) {
        if (b->kind == Kind::Negate) {
            b = b->parts[0];
            minus = !minus;
        }
        if (is_number(*b, "0")) return a;
        if (is_number(*a, "0")) return minus ? negated(b) : b;
        return node(minus ? Kind::Subtract : Kind::Add, {a, b});
    }

    static ExpressionPtr quotient(ExpressionPtr a, ExpressionPtr b) {
        bool minus = false;
        for (ExpressionPtr* const part : {&a, &b}) {
            if ((*part)->kind != Kind::Negate) continue;
            *part = (*part)->parts[0];
            minus = !minus;
        }
        ExpressionPtr result = is_number(*b, "1") ? a : node(Kind::Divide, {a, b});
        return minus ? negated(result) : result;
    }

    static void add_factors(const ExpressionPtr& e, std::vector<ExpressionPtr>& factors,
                            bool& minus) {
        if (e->kind == Kind::Negate) {
            minus = !minus;
            return add_factors(e->parts[0], factors, minus);
        }
        if (e->kind != Kind::Multiply) return factors.push_back(e);
        for (const ExpressionPtr& part : e->parts) add_factors(part, factors, minus);
    }

    // All that is the same for every x becomes one number at the front: 19.62s for 2 a s.
    ExpressionPtr product(const ExpressionPtr& e) const {
        std::vector<ExpressionPtr> factors;
        bool minus = false;
        add_factors(e, factors, minus);
        const bool has_number = std::ranges::any_of(factors, [this](const ExpressionPtr& factor) {
            return has_names(*factor) && !has_cells(*factor);
        });
        double coefficient = 1;
        std::vector<ExpressionPtr> rest;
        for (const ExpressionPtr& factor : factors) {
            if (has_number && !has_cells(*factor)) {
                const std::optional<double> value = value_of(*factor);
                if (!value) return e;
                coefficient *= *value;
                continue;
            }
            ExpressionPtr part = write(factor);
            if (part->kind == Kind::Negate) {
                minus = !minus;
                part = part->parts[0];
            }
            rest.push_back(std::move(part));
        }
        if (has_number) {
            const ExpressionPtr front = written(std::fabs(coefficient));
            if (is_number(*front, "0")) return front;
            minus = minus != (coefficient < 0);
            if (!is_number(*front, "1")) rest.insert(rest.begin(), front);
        }
        ExpressionPtr result = rest.front();
        for (std::size_t k = 1; k < rest.size(); ++k) {
            result = node(Kind::Multiply, {std::move(result), rest[k]});
        }
        return minus ? negated(result) : result;
    }

    const Values& values_;
    const ColumnPlaces& columns_;
    expr::AngleMode angle_mode_;
    int digits_;
};

}  // namespace

FitCurve curve_of_fit(const FitLine& fit, const TableNames& table,
                      const std::vector<ExpressionPtr>& formulas,
                      const std::function<Range(const ExpressionPtr&)>& values) {
    return CurveFinder(fit, table, formulas, values).find();
}

ExpressionPtr with_numbers(const ExpressionPtr& expression, const Values& values,
                           const ColumnPlaces& columns, expr::AngleMode angle_mode, int digits) {
    return NumberWriter(values, columns, angle_mode, digits).write(expression);
}

}  // namespace calc::sheet
