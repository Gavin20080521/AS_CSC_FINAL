#include "calc/sheet/evaluator.hpp"

#include <algorithm>
#include <cmath>
#include <format>
#include <limits>
#include <map>
#include <memory>
#include <numeric>
#include <optional>
#include <utility>
#include <vector>

#include "calc/expr/arithmetic.hpp"
#include "calc/expr/display.hpp"

namespace calc::sheet {
namespace {

using expr::ErrorKind;
using expr::Result;
using expr::Span;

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

// above/below in lowest terms, with below at least 1.
struct Fraction {
    double above;
    double below;
};

std::optional<Fraction> whole_fraction(double above, double below) {
    const auto fits = [](double number) {
        return std::trunc(number) == number && number != 0 && std::fabs(number) <= 1000;
    };
    if (!fits(above) || !fits(below)) return std::nullopt;
    const int divisor = std::gcd(static_cast<int>(above), static_cast<int>(below));
    const double sign = below < 0 ? -1 : 1;
    return Fraction{sign * above / divisor, sign * below / divisor};
}

class Evaluator {
  public:
    explicit Evaluator(expr::AngleMode angle_mode) : angle_mode_(angle_mode) {}

    Result<double> value_of(const Expression& e, double parameter) {
        switch (e.kind) {
            case Kind::Number:
            case Kind::Constant:
            case Kind::Ans:
            case Kind::Variable:
                return e.value;
            case Kind::Parameter:
                return parameter == 0 ? 0.0 : parameter;  // never -0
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
            case Kind::Integral:  // the sheet calculates integrals first (integral.hpp)
                return expr::fail(ErrorKind::Domain, "An integral cannot be calculated here yet",
                                  {});
            default: {
                const Result<double> left = value_of(*e.parts[0], parameter);
                if (!left) return left;
                const Result<double> right = value_of(*e.parts[1], parameter);
                if (!right) return right;
                return expr::apply_operator(operator_kind(e.kind), *left, *right, {}, {});
            }
        }
    }

    // After an error in a function of the sheet: which one, such as "f(0)". Otherwise empty.
    const std::string& failed_in() const { return failed_in_; }

  private:
    // base^exponent. If the exponent is written as a fraction of whole numbers, it means a root:
    // (-8)^(1/3) is -2, and 8^(2/3) is exactly 4. The terminal program only looks at the value of
    // the exponent (rule N7), where 1/3 is a decimal like any other.
    Result<double> power(const Expression& e, double parameter) {
        const Result<double> base = value_of(*e.parts[0], parameter);
        if (!base) return base;

        const Expression& written = *e.parts[1];
        const bool minus = written.kind == Kind::Negate && written.parts[0]->kind == Kind::Divide;
        const Expression& quotient = minus ? *written.parts[0] : written;
        if (quotient.kind != Kind::Divide) {
            const Result<double> exponent = value_of(written, parameter);
            if (!exponent) return exponent;
            return real_power(*base, *exponent);
        }
        Result<double> above = value_of(*quotient.parts[0], parameter);
        if (!above) return above;
        if (minus) above = -*above;
        const Result<double> below = value_of(*quotient.parts[1], parameter);
        if (!below) return below;
        if (const std::optional<Fraction> fraction = whole_fraction(*above, *below)) {
            return root_power(*base, *fraction);
        }
        const Result<double> exponent =
            expr::apply_operator(expr::NodeKind::Divide, *above, *below, {}, {});
        if (!exponent) return exponent;
        return real_power(*base, *exponent);
    }

    static Result<double> real_power(double base, double exponent) {
        if (base < 0 && std::trunc(exponent) != exponent) {
            return expr::fail(ErrorKind::Domain,
                              "A negative number to this power is not a real number", {});
        }
        return expr::apply_operator(expr::NodeKind::Power, base, exponent, {}, {});
    }

    Result<double> root_power(double base, Fraction exponent) const {
        if (base < 0 && std::fmod(exponent.below, 2) == 0) {
            return expr::fail(ErrorKind::Domain,
                              "An even root of a negative number is not a real number", {});
        }
        const expr::ArgumentValue arguments[] = {{base, {}}, {exponent.below, {}}};
        const Result<double> root =
            expr::apply_builtin(expr::Builtin::Root, arguments, {}, angle_mode_);
        if (!root) return root;
        return expr::apply_operator(expr::NodeKind::Power, *root, exponent.above, {}, {});
    }

    Result<double> call_builtin(const Expression& call, double parameter) {
        expr::ArgumentValue arguments[2];  // no built-in function takes more
        for (std::size_t i = 0; i < call.parts.size(); ++i) {
            const Result<double> value = value_of(*call.parts[i], parameter);
            if (!value) return value;
            arguments[i].value = *value;
        }
        return expr::apply_builtin(call.builtin->id, {arguments, call.parts.size()}, {},
                                   angle_mode_);
    }

    // f(2): the expression of f, with 2 for its x.
    Result<double> call_function(const Expression& call, double parameter) {
        const Result<double> argument = value_of(*call.parts[0], parameter);
        if (!argument) return argument;
        Result<double> value = value_of(*call.parts[1], *argument);
        if (!value && failed_in_.empty()) {  // only the innermost function: that is where it is
            failed_in_ = std::format("{}({})", call.name, expr::format_for_display(*argument));
        }
        return value;
    }

    expr::AngleMode angle_mode_;
    std::string failed_in_;
};

}  // namespace

Prepared prepare(const Expression& expression, const Values& values) {
    Expression filled_in = expression;
    Prepared prepared{.steps = 1};
    if (expression.kind == Kind::Ans) filled_in.value = values.ans;
    if (expression.kind == Kind::Variable) {
        filled_in.value = values.variables.find(expression.name)->second;
    }
    const auto count = [&prepared](const Prepared& part) {
        prepared.steps += part.steps;
        prepared.depth = std::max(prepared.depth, part.depth);
    };
    for (ExpressionPtr& part : filled_in.parts) {
        const Prepared prepared_part = prepare(*part, values);
        count(prepared_part);
        part = prepared_part.expression;
    }
    if (expression.kind == Kind::Call) {
        const Prepared& function = values.functions.find(expression.name)->second;
        count(function);
        filled_in.parts.push_back(function.expression);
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
    Prepared result{.expression = expression, .steps = 1};
    for (const ExpressionPtr& part : expression->parts) {
        const Prepared inner = measure(part, measured);
        result.steps = std::min(result.steps + inner.steps, kCountedSteps);  // never overflows
        result.depth = std::max(result.depth, inner.depth);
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

std::expected<double, std::string> evaluate(const Prepared& prepared, expr::AngleMode angle_mode,
                                            double parameter) {
    Evaluator evaluator(angle_mode);
    Result<double> value = evaluator.value_of(*prepared.expression, parameter);
    if (value) return *value;
    if (evaluator.failed_in().empty()) return std::unexpected(std::move(value.error().message));
    return std::unexpected(evaluator.failed_in() + ": " + value.error().message);
}

}  // namespace calc::sheet
