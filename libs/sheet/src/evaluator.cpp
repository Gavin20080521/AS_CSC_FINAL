#include "calc/sheet/evaluator.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <string_view>
#include <utility>
#include <vector>

#include "calc/expr/arithmetic.hpp"
#include "calc/sheet/derivative.hpp"
#include "calc/sheet/exact.hpp"
#include "calc/sheet/special.hpp"
#include "complex_evaluator.hpp"
#include "failure.hpp"
#include "names.hpp"
#include "root_exponent.hpp"

namespace calc::sheet {
namespace {

using expr::Builtin;
using expr::ErrorKind;
using expr::Result;

expr::NodeKind operator_kind(Kind kind) {
    switch (kind) {
        case Kind::Add:
            return expr::NodeKind::Add;
        case Kind::Subtract:
            return expr::NodeKind::Subtract;
        case Kind::Multiply:
            return expr::NodeKind::Multiply;
        case Kind::Divide:
            return expr::NodeKind::Divide;
        default:
            return expr::NodeKind::Power;
    }
}

class Evaluator {
  public:
    explicit Evaluator(expr::AngleMode angle_mode, std::span<const double> row = {})
        : angle_mode_(angle_mode), row_(row) {}

    const Failure& failure() const { return failure_; }

    Result<double> value_of(const Expression& e, double parameter) {
        switch (e.kind) {
            case Kind::Number:
            case Kind::Constant:
            case Kind::Ans:
            case Kind::Variable:
                return e.value;
            case Kind::Parameter:
                return parameter == 0 ? 0.0 : parameter;  // never -0
            case Kind::Column:
                if (const auto number = number_in_row(e, row_)) return *number;
                return expr::fail(ErrorKind::Domain, "This cannot be calculated here yet", {});
            case Kind::Negate: {
                const Result<double> value = value_of(*e.parts[0], parameter);
                if (!value) return value;
                return *value == 0 ? 0.0 : -*value;
            }
            case Kind::Builtin:
                return call_builtin(e, parameter);
            case Kind::Call:
                return call_function(e, parameter);
            case Kind::Power:
                return power(e, parameter);
            case Kind::Special:
                return call_special(e, parameter);
            case Kind::Derivative:  // the sheet calculates them first, but there is none of x!
                if (e.parts[0]->kind == Kind::Special) {
                    return expr::fail(ErrorKind::Domain, why_no_derivative(*e.parts[0]), {});
                }
                [[fallthrough]];
            case Kind::Integral:
            case Kind::List:  // without_lists() calculates these first
            case Kind::Dots:
            case Kind::Index:
            case Kind::NamedList:
            case Kind::NamedMatrix:
            case Kind::Complex:  // see complex_evaluator.hpp
                return expr::fail(ErrorKind::Domain, "This cannot be calculated here yet", {});
            default: {
                const Result<double> left = value_of(*e.parts[0], parameter);
                if (!left) return left;
                const Result<double> right = value_of(*e.parts[1], parameter);
                if (!right) return right;
                Result<double> result =
                    expr::apply_operator(operator_kind(e.kind), *left, *right, {}, {});
                if (!result) note(result, e, *left, *right);
                return result;
            }
        }
    }

  private:
    void note(const Result<double>& result, const Expression& operation, double left,
              double right = 0) {
        failure_.set(operation, result.error().kind, left, right);
    }

    // base^exponent, which is a root if the exponent is written as a fraction (root_exponent.hpp).
    Result<double> power(const Expression& e, double parameter) {
        const Result<double> base = value_of(*e.parts[0], parameter);
        if (!base) return base;

        const Expression& written = *e.parts[1];
        const Expression* const quotient = written_quotient(written);
        if (quotient == nullptr) {
            const Result<double> exponent = value_of(written, parameter);
            if (!exponent) return exponent;
            return real_power(e, *base, *exponent);
        }
        Result<double> above = value_of(*quotient->parts[0], parameter);
        if (!above) return above;
        if (quotient != &written) above = -*above;
        const Result<double> below = value_of(*quotient->parts[1], parameter);
        if (!below) return below;
        if (const auto fraction = root_exponent(*above, *below)) {
            Result<double> result = root_power(*base, *fraction);
            if (!result) note(result, e, *base, fraction->below);
            return result;
        }
        const Result<double> exponent =
            expr::apply_operator(expr::NodeKind::Divide, *above, *below, {}, {});
        if (!exponent) {
            note(exponent, *quotient, *above, *below);
            return exponent;
        }
        return real_power(e, *base, *exponent);
    }

    // For the power `e`.
    Result<double> real_power(const Expression& e, double base, double exponent) {
        Result<double> result = expr::apply_operator(expr::NodeKind::Power, base, exponent, {}, {});
        if (!result) note(result, e, base, exponent);
        return result;
    }

    Result<double> root_power(double base, RootExponent exponent) const {
        const expr::ArgumentValue arguments[] = {{base, {}}, {exponent.below, {}}};
        const Result<double> root = expr::apply_builtin(Builtin::Root, arguments, {}, angle_mode_);
        if (!root) return root;
        return expr::apply_operator(expr::NodeKind::Power, *root, exponent.above, {}, {});
    }

    Result<double> call_builtin(const Expression& call, double parameter) {
        // sin(810°) and sin(-810°) in radians: in degrees they have no rounding errors, as
        // 810·π/180 has.
        const Expression& first = *call.parts[0];
        const bool negative = first.kind == Kind::Negate;
        const Expression* const angle = degrees_of(negative ? *first.parts[0] : first);
        if (angle != nullptr && takes_angle(call.builtin->id)) {
            const Result<double> value = value_of(*angle, parameter);
            if (!value) return value;
            const expr::ArgumentValue argument[] = {{negative ? -*value : *value, {}}};
            Result<double> result =
                expr::apply_builtin(call.builtin->id, argument, {}, expr::AngleMode::Degrees);
            if (!result) note(result, call, argument[0].value);
            return result;
        }
        expr::ArgumentValue arguments[2];  // no built-in function takes more
        for (std::size_t i = 0; i < call.parts.size(); ++i) {
            const Result<double> value = value_of(*call.parts[i], parameter);
            if (!value) return value;
            arguments[i].value = *value;
        }
        Result<double> result =
            expr::apply_builtin(call.builtin->id, {arguments, call.parts.size()}, {}, angle_mode_);
        if (!result) note(result, call, arguments[0].value, arguments[1].value);
        return result;
    }

    // 5! or P(85 < X < 115)
    Result<double> call_special(const Expression& call, double parameter) {
        std::array<double, kMostSpecialParts> values{};
        if (has_special_value(call)) {
            for (std::size_t i = 0; i < call.parts.size(); ++i) {
                const Result<double> value = value_of(*call.parts[i], parameter);
                if (!value) return value;
                values[i] = *value;
            }
            const auto result =
                special_value(call, {values.data(), call.parts.size()}, angle_mode_);
            if (result) return *result == 0 ? 0.0 : *result;  // never -0
        }
        failure_.set(call, ErrorKind::Domain, 0);
        failure_.operands = values;
        return expr::fail(ErrorKind::Domain, "", {});
    }

    static bool takes_angle(Builtin id) {
        return id == Builtin::Sin || id == Builtin::Cos || id == Builtin::Tan;
    }

    // f(2): the expression of f, with 2 for its x.
    Result<double> call_function(const Expression& call, double parameter) {
        const Result<double> argument = value_of(*call.parts[0], parameter);
        if (!argument) return argument;
        Result<double> value = value_of(*call.parts[1], *argument);
        if (!value) failure_.leave(call, {*argument, 0});
        return value;
    }

    expr::AngleMode angle_mode_;
    std::span<const double> row_;
    Failure failure_;
};

// A part of an expression, and the calls of functions around it: the innermost one, and the
// outermost one, which is in the line itself.
struct Part {
    const Expression* expression = nullptr;
    const Expression* function = nullptr;
    const Expression* call = nullptr;
    ExpressionPtr kept{};  // `expression`, if it is not a part of a longer-lived one
};

// Why the part has no value.
Problem problem_of(const Failure& failure, const Part& part, expr::AngleMode angle_mode) {
    if (failure.operation == nullptr && failure.not_real == nullptr) {
        return {.message = "This cannot be calculated here yet"};
    }
    Reason reason = reason_of(failure, failure.kind, angle_mode);
    // What is wrong in a function is in another line. Here it is the call that has no value.
    if (failure.function != nullptr) {
        reason.message = std::format("{}({}): {}", shown_function(failure.function->name),
                                     shown_number(failure.x), reason.message);
        reason.part = failure.call;
    } else if (part.function != nullptr) {
        reason.message =
            std::format("{}(x): {}", shown_function(part.function->name), reason.message);
    }
    if (part.call != nullptr) reason.part = part.call;
    return {.message = std::move(reason.message), .from = reason.part->from, .to = reason.part->to};
}

// The same for real numbers only. Empty if the part has a value.
Problem problem_of(const Part& part, expr::AngleMode angle_mode, double parameter,
                   std::span<const double> row = {}) {
    Evaluator evaluator(angle_mode, row);
    const Result<double> value = evaluator.value_of(*part.expression, parameter);
    if (value) return {};
    if (evaluator.failure().operation == nullptr) return {.message = value.error().message};
    return problem_of(evaluator.failure(), part, angle_mode);
}

// "−4 is negative", "b^2 − 4a c is −16", or for √x in f(−4): "in f(−4) x is −4"
std::string text_of(const NegativeNumber& negative) {
    const std::string value = shown_number(negative.value);
    const std::string text = text_of_part(*negative.part);
    const std::string reason =
        text.empty() ? value + " is negative" : std::format("{} is {}", text, value);
    if (negative.function == nullptr) return reason;
    return std::format("in {}({}) {}", shown_function(negative.function->name),
                       shown_number(negative.x), reason);
}

// Whether the value of the part changes with x. Adds the parts of it that do not to `constants`,
// each as large as it can be.
bool changes_with_x(const Part& part, std::vector<Part>& constants) {
    const Expression& e = *part.expression;
    if (e.kind == Kind::Parameter || e.kind == Kind::Column) return true;
    if (e.kind == Kind::Call) {  // f(x), and the expression of f, with an x of its own
        if (!changes_with_x({e.parts[0].get(), part.function, part.call}, constants)) return false;
        const Part inside{e.parts[1].get(), &e, part.call == nullptr ? &e : part.call};
        if (!changes_with_x(inside, constants)) constants.push_back(inside);
        return true;
    }
    std::vector<Part> unchanged;
    for (const ExpressionPtr& inner : e.parts) {
        const Part inside{inner.get(), part.function, part.call};
        if (!changes_with_x(inside, constants)) unchanged.push_back(inside);
    }
    if (unchanged.size() == e.parts.size()) return false;
    constants.insert(constants.end(), unchanged.begin(), unchanged.end());
    // x/0 and root(x, 1.5) have no value for any x because of their second part alone, just as 1/0
    // and root(1, 1.5).
    const bool second_decides =
        e.kind == Kind::Divide || (e.kind == Kind::Builtin && e.builtin->id == Builtin::Root);
    // So has nCr(x, 2.5), and P(X < x) if the standard deviation of X is -1.
    if ((second_decides && !unchanged.empty() &&
         unchanged.back().expression == e.parts.back().get()) ||
        (e.kind == Kind::Special && !unchanged.empty())) {
        Expression of_one = e;
        for (std::size_t i = 0; i < e.parts.size(); ++i) {
            const auto is_same = [&](const Part& other) {
                return other.expression == e.parts[i].get();
            };
            if (std::ranges::any_of(unchanged, is_same)) continue;
            const Expression one =
                e.kind == Kind::Special ? good_number(e, i) : Expression{.value = 1, .name = "1"};
            of_one.parts[i] = std::make_shared<const Expression>(one);
        }
        Part whole{.function = part.function, .call = part.call};
        whole.kept = std::make_shared<const Expression>(std::move(of_one));
        whole.expression = whole.kept.get();
        constants.push_back(std::move(whole));
    }
    return true;
}

}  // namespace

Prepared prepare(const Expression& expression, const Values& values, const ColumnPlaces& columns) {
    Expression filled_in = expression;
    Prepared prepared{.steps = 1};
    // Whether the value of the name is a list or a matrix, or not a real number
    const auto fill_in_other = [&](std::string_view name) {
        const auto complex = values.complex.find(name);
        if (complex != values.complex.end()) {
            filled_in.kind = Kind::Complex;
            filled_in.value = complex->second.re;
            filled_in.imaginary = complex->second.im;
        } else if (values.lists.contains(name)) {
            filled_in.kind = Kind::NamedList;
            filled_in.value = -1;
        } else if (values.matrices.contains(name)) {
            filled_in.kind = Kind::NamedMatrix;
        } else {
            return false;
        }
        filled_in.name = name;
        return true;
    };
    if (expression.kind == Kind::Ans && !fill_in_other(kAns)) filled_in.value = values.ans;
    if (expression.kind == Kind::Variable) {
        const auto column = columns.find(expression.name);
        if (column != columns.end()) {
            filled_in.kind = Kind::Column;
            filled_in.value = static_cast<double>(column->second);
        } else if (!fill_in_other(expression.name)) {
            filled_in.value = values.variables.at(expression.name);
        }
    }
    prepared.complex = filled_in.kind == Kind::Complex;
    const auto count = [&prepared](const Prepared& part) {
        prepared.steps += part.steps;
        prepared.depth = std::max(prepared.depth, part.depth);
        prepared.complex = prepared.complex || part.complex;
    };
    for (ExpressionPtr& part : filled_in.parts) {
        const Prepared prepared_part = prepare(*part, values, columns);
        count(prepared_part);
        part = prepared_part.expression;
    }
    if (expression.kind == Kind::Call) {
        const Prepared& function = values.functions.at(expression.name);
        count(function);
        filled_in.parts.push_back(function.expression);
    }
    if (expression.kind == Kind::Special && is_about_random(expression) &&
        !expression.name.empty()) {
        const RandomVariable& x = values.randoms.at(expression.name);
        filled_in.distribution = x.kind;
        for (const Prepared& number : x.numbers) {
            count(number);
            filled_in.parts.push_back(number.expression);
        }
    }
    ++prepared.depth;
    prepared.expression = std::make_shared<const Expression>(std::move(filled_in));
    return prepared;
}

namespace {

// A part that the expression has twice is calculated twice, so its steps count twice; but each
// part is measured once, so that this is quick however often parts are shared.
Prepared measure(const ExpressionPtr& expression, std::map<const Expression*, Prepared>& measured) {
    constexpr std::size_t kCountedSteps = std::numeric_limits<std::size_t>::max() / 4;
    const auto found = measured.find(expression.get());
    if (found != measured.end()) return found->second;
    Prepared result{
        .expression = expression, .steps = 1, .complex = expression->kind == Kind::Complex};
    for (const ExpressionPtr& part : expression->parts) {
        const Prepared inner = measure(part, measured);
        result.steps = std::min(result.steps + inner.steps, kCountedSteps);  // never overflows
        result.depth = std::max(result.depth, inner.depth);
        result.complex = result.complex || inner.complex;
    }
    ++result.depth;
    measured.emplace(expression.get(), result);
    return result;
}

}  // namespace

Prepared measure(const ExpressionPtr& expression) {
    std::map<const Expression*, Prepared> measured;
    return measure(expression, measured);
}

std::optional<double> number_in_row(const Expression& column, std::span<const double> row) {
    if (!(column.value >= 0 && column.value < static_cast<double>(row.size()))) return std::nullopt;
    return row[static_cast<std::size_t>(column.value)];
}

std::optional<double> evaluate(const Prepared& prepared, expr::AngleMode angle_mode,
                               double parameter, std::span<const double> row) {
    if (prepared.complex) {
        const auto z =
            calculate_complex(*prepared.expression, angle_mode, {parameter, 0}, row).value;
        return z && z->is_real() ? std::optional(z->value.re) : std::nullopt;
    }
    const Result<double> value =
        Evaluator(angle_mode, row).value_of(*prepared.expression, parameter);
    if (!value) return std::nullopt;
    return *value;
}

Problem why_no_value(const Prepared& prepared, expr::AngleMode angle_mode, double parameter,
                     std::span<const double> row) {
    const Part all{prepared.expression.get()};
    if (!prepared.complex) return problem_of(all, angle_mode, parameter, row);
    ComplexOutcome found = calculate_complex(*prepared.expression, angle_mode, {parameter, 0}, row);
    if (found.value && found.value->is_real()) return {};
    if (found.value) {
        found.failure = {.not_real = all.expression, .value = found.value->value};
    }
    return problem_of(found.failure, all, angle_mode);
}

std::expected<ComplexValue, Problem> evaluate_complex(const Prepared& prepared,
                                                      expr::AngleMode angle_mode,
                                                      const Complex& parameter) {
    const ComplexOutcome found = calculate_complex(*prepared.expression, angle_mode, parameter);
    if (!found.value) {
        const Failure& failure = found.failure;
        if (!prepared.complex && failure.operation == nullptr && failure.not_real == nullptr) {
            return std::unexpected(why_no_value(prepared, angle_mode));  // there is none of (5!)'
        }
        return std::unexpected(problem_of(failure, Part{prepared.expression.get()}, angle_mode));
    }
    ComplexValue value{.value = found.value->value};
    if (found.negative.part != nullptr) value.because = text_of(found.negative);
    return value;
}

bool is_never_real(const Prepared& prepared, expr::AngleMode angle_mode,
                   std::span<const double> row) {
    if (!prepared.complex) return false;
    bool has_value = false;
    // From near 0 to 200, on both sides. e^(i x) is real at 0 and π, so not at such numbers.
    for (double x = 0.00713; x < 200; x *= 1.37) {
        for (const double at : {x, -x}) {
            const auto z = calculate_complex(*prepared.expression, angle_mode, {at, 0}, row).value;
            if (z && z->is_real()) return false;
            has_value = has_value || z.has_value();
        }
    }
    return has_value;
}

std::optional<Problem> why_never_a_value(const Prepared& prepared, expr::AngleMode angle_mode) {
    std::vector<Part> constants;
    const Part all{prepared.expression.get()};
    if (!changes_with_x(all, constants)) constants.push_back(all);
    for (const Part& part : constants) {
        if (prepared.complex) {
            const ComplexOutcome found = calculate_complex(*part.expression, angle_mode);
            if (!found.value) return problem_of(found.failure, part, angle_mode);
        } else if (!Evaluator(angle_mode).value_of(*part.expression, 0)) {
            return problem_of(part, angle_mode, 0);
        }
    }
    return std::nullopt;
}

bool is_too_large(const Prepared& prepared, expr::AngleMode angle_mode, double parameter) {
    if (prepared.complex) {
        const ComplexOutcome found =
            calculate_complex(*prepared.expression, angle_mode, {parameter, 0});
        return !found.value && found.failure.kind == ErrorKind::Overflow;
    }
    const Result<double> value = Evaluator(angle_mode).value_of(*prepared.expression, parameter);
    return !value && value.error().kind == ErrorKind::Overflow;
}

}  // namespace calc::sheet
