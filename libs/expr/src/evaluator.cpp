#include "calc/expr/evaluator.hpp"

#include <cmath>
#include <format>
#include <optional>
#include <string>
#include <vector>

#include "calc/expr/builtins.hpp"
#include "calc/expr/limits.hpp"
#include "calc/expr/parser.hpp"
#include "calc/expr/trig.hpp"

namespace calc::expr {
namespace {

// base^exponent. The two cases that have no real result are errors; std::pow would return
// infinity or NaN for them.
Result<double> power(double base, double exponent, Span span) {
    if (base == 0 && exponent < 0) {  // N8: 0^-n is 1/0^n
        return fail(ErrorKind::DivideByZero, "Division by zero", span);
    }
    // N7: a negative base needs a whole-number exponent. Only the double itself counts: 1/3
    // is not a whole number, so (-8)^(1/3) is an error, but 2/2 is exactly 1.
    if (base < 0 && std::trunc(exponent) != exponent) {
        return fail(ErrorKind::Domain,
                    "A negative number can only be raised to a whole-number power (for a root, "
                    "use cbrt(-8) or root(-8, 3))",
                    span);
    }
    return std::pow(base, exponent);  // 0^0 is 1 (N8)
}

// Whether k^n is exactly x, for whole numbers k >= 2 and n >= 1. k^i at least doubles with
// each step, so it is larger than x (at most about 1.8e308) within 1100 steps, and the loop
// stops there even when n is huge.
bool is_exact_power(double k, double n, double x) {
    double product = 1;
    for (int i = 0; i < n; ++i) {
        product *= k;
        if (product > x) return false;
    }
    return product == x;
}

// The n-th root of x >= 0, for a whole number n >= 1 (N10). n = 2 and n = 3 use sqrt and
// cbrt. Other n use pow(x, 1/n), but 1/n is rounded, so pow can miss a whole-number root in
// the last bit: pow(1e6, 1.0/6) is 9.999999999999998. So when the nearest whole number k
// has k^n exactly equal to x, k is the root: root(1e6, 6) is exactly 10.
double nth_root(double x, double n) {
    if (n == 1) return x;
    double root = 0;
    if (n == 2) {
        root = std::sqrt(x);
    } else if (n == 3) {
        root = std::cbrt(x);
    } else {
        root = std::pow(x, 1 / n);
    }
    const double k = std::round(root);
    if (k >= 2 && k != root && is_exact_power(k, n, x)) return k;
    return root;
}

// root(x, n), rule N10.
Result<double> root(double x, double n, const Node& call) {
    if (n < 1 || std::trunc(n) != n) {  // mark n
        return fail(ErrorKind::Argument, "root(x, n) needs a whole number n of at least 1",
                    call.arguments[1]->span);
    }
    if (x >= 0) return nth_root(x, n);
    // An even root of a negative number: the mistake is in x and n together, as in N7, so
    // mark the whole call.
    if (std::fmod(n, 2) == 0) {
        return fail(ErrorKind::Domain, "root(x, n) with a negative x needs an odd n", call.span);
    }
    return -nth_root(-x, n);
}

// The function that a Call node names, applied to the values of its arguments (rules
// N9-N17), with angles in `angle_mode`. An error marks the argument that is wrong, or the
// whole call when only the arguments together are wrong.
Result<double> apply_function(const Node& call, const std::vector<double>& values,
                              AngleMode angle_mode) {
    const double x = values[0];
    const Span x_span = call.arguments[0]->span;
    switch (call.builtin->id) {
        case Builtin::Sqrt:  // N11
            if (x < 0) {
                return fail(ErrorKind::Domain, "A negative number has no real square root", x_span);
            }
            return std::sqrt(x);
        case Builtin::Cbrt:  // N9: every real number has one
            return x < 0 ? -nth_root(-x, 3) : nth_root(x, 3);
        case Builtin::Root:
            return root(x, values[1], call);
        case Builtin::Abs:  // N13
            return std::fabs(x);
        case Builtin::Exp:  // N13: a result too large is caught as an overflow by the caller
            return std::exp(x);
        case Builtin::Ln:  // N12
            if (x <= 0) return fail(ErrorKind::Domain, "ln(x) needs x greater than 0", x_span);
            return std::log(x);
        case Builtin::Log:  // N12: to base 10
            if (x <= 0) return fail(ErrorKind::Domain, "log(x) needs x greater than 0", x_span);
            return std::log10(x);
        case Builtin::Sin:  // N14, N15
            return sine(x, angle_mode);
        case Builtin::Cos:
            return cosine(x, angle_mode);
        case Builtin::Tan:  // N16
            if (const std::optional<double> value = tangent(x, angle_mode)) return *value;
            return fail(ErrorKind::Domain,
                        angle_mode == AngleMode::Degrees
                            ? "tan(x) is undefined when x is an odd multiple of 90 degrees"
                            : "tan(x) is undefined when x is an odd multiple of pi/2",
                        x_span);
        case Builtin::Asin:  // N17
            if (x < -1 || x > 1) {
                return fail(ErrorKind::Domain, "asin(x) needs x from -1 to 1", x_span);
            }
            return arcsine(x, angle_mode);
        case Builtin::Acos:
            if (x < -1 || x > 1) {
                return fail(ErrorKind::Domain, "acos(x) needs x from -1 to 1", x_span);
            }
            return arccosine(x, angle_mode);
        case Builtin::Atan:
            return arctangent(x, angle_mode);
        case Builtin::Pi:
        case Builtin::E:
        case Builtin::Ans:
            break;  // constants and Ans are never called
    }
    return fail(ErrorKind::Syntax, "Unknown function", call.span);  // not reached
}

// The last check of every operator and function. The operands were finite (every successful
// result is), and the cases without a result (0/0, 0^-1, (-8)^0.5, sqrt(-1), ...) were caught
// before, so a result that is not finite can only mean overflow (N4), as in 10^400 or
// exp(1000).
Result<double> checked(double result, Span span) {
    if (!std::isfinite(result)) {
        return fail(ErrorKind::Overflow, "Overflow: the result is too large", span);
    }
    return result == 0 ? 0.0 : result;  // N6: never produce -0
}

}  // namespace

Result<double> evaluate(const Node& node, const Context& context) {
    switch (node.kind) {
        case NodeKind::Number:
        case NodeKind::Constant:
            return node.value;
        case NodeKind::Ans:
            return context.ans;     // R10: the last result, or 0
        case NodeKind::Variable: {  // R11; parse() let it through only if it has a value
            const auto found = context.variables.find(node.variable);
            if (found == context.variables.end()) {
                return fail(ErrorKind::Syntax,
                            std::format("Unknown name '{}'", std::string(1, node.variable)),
                            node.span);
            }
            return found->second;
        }
        case NodeKind::Negate: {
            Result<double> operand = evaluate(*node.left, context);
            if (!operand) return operand;
            return *operand == 0 ? 0.0 : -*operand;  // N6: never produce -0
        }
        case NodeKind::Call: {
            std::vector<double> values;  // the arguments, from left to right
            for (const NodePtr& argument : node.arguments) {
                Result<double> value = evaluate(*argument, context);
                if (!value) return value;
                values.push_back(*value);
            }
            const Result<double> result = apply_function(node, values, context.angle_mode);
            if (!result) return result;
            return checked(*result, node.span);
        }
        case NodeKind::Add:
        case NodeKind::Subtract:
        case NodeKind::Multiply:
        case NodeKind::Divide:
        case NodeKind::Power: {
            Result<double> left = evaluate(*node.left, context);
            if (!left) return left;
            Result<double> right = evaluate(*node.right, context);
            if (!right) return right;

            double result = 0;
            switch (node.kind) {
                case NodeKind::Add:
                    result = *left + *right;
                    break;
                case NodeKind::Subtract:
                    result = *left - *right;
                    break;
                case NodeKind::Multiply:
                    result = *left * *right;
                    break;
                case NodeKind::Divide:
                    if (*right == 0) {  // N3, including 0/0: point at the divisor
                        return fail(ErrorKind::DivideByZero, "Division by zero", node.right->span);
                    }
                    result = *left / *right;
                    break;
                default: {  // Power: an error marks the whole power, such as (-8)^(1/3)
                    const Result<double> raised = power(*left, *right, node.span);
                    if (!raised) return raised;
                    result = *raised;
                    break;
                }
            }
            return checked(result, node.span);
        }
    }
    return fail(ErrorKind::Syntax, "Unknown node", node.span);  // not reached
}

Result<LineValue> evaluate_line(std::string_view input, const Context& context) {
    if (input.size() > kMaxInputLength) {
        return fail(ErrorKind::Limit,
                    std::format("Input is too long: {} characters (the limit is {})", input.size(),
                                kMaxInputLength),
                    Span{kMaxInputLength, input.size()});
    }
    Result<Statement> statement = parse(input, context.variables);
    if (!statement) return std::unexpected(statement.error());
    Result<double> value = evaluate(*statement->expression, context);
    if (!value) return std::unexpected(value.error());
    return LineValue{*value, statement->store_into, statement->as_fraction};
}

}  // namespace calc::expr
