#include "calc/expr/evaluator.hpp"

#include <cmath>
#include <cstddef>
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

// A function that is being calculated, and the one that uses it. For Y2(3) with Y2=2Y1(x), while
// Y1 is calculated: Y1 with x = 3, used by Y2 with x = 3, which no function uses.
struct Frame {
    FunctionCall call;
    const Frame* used_by = nullptr;
};

// Why the function of `frame` cannot use `digit` (N18): `digit` is being calculated already, so
// its value would depend on itself. "Y4 uses itself", or "Y5 uses Y6, which uses Y5".
std::string circular_reference(char digit, const Frame* frame) {
    std::string path = function_name(digit);  // written from the end to the start
    for (; frame->call.digit != digit; frame = frame->used_by) {
        path = function_name(frame->call.digit) + ", which uses " + path;
    }
    if (path == function_name(digit)) path = "itself";
    return std::format("Circular reference: {} uses {}", function_name(digit), path);
}

// Calculates one syntax tree. Counts what the calculation does, so that it ends soon even when
// functions use each other very often.
//
// value_of() and calculate() call each other once for every level of the trees, so they leave the
// rest to other functions and keep few local variables: what one level needs on the stack counts
// up to kMaxEvaluationDepth times.
class Evaluator {
  public:
    explicit Evaluator(const Context& context) : context_(context) {}

    // The value of `node`, which is part of the text of the function in `frame`, or of the line
    // itself if `frame` is nullptr.
    Result<double> value_of(const Node& node, const Frame* frame) {
        if (depth_ == kMaxEvaluationDepth) return too_deep(node.span);
        ++depth_;
        Result<double> value = calculate(node, frame);
        --depth_;
        return value;
    }

    std::size_t function_calls() const { return function_calls_; }

  private:
    static std::unexpected<Error> too_deep(Span span) {
        return fail(ErrorKind::Limit,
                    std::format("Too deeply nested: the functions that use each other have more "
                                "than {} levels together",
                                kMaxEvaluationDepth),
                    span);
    }

    Result<double> calculate(const Node& node, const Frame* frame) {
        switch (node.kind) {
            case NodeKind::Number:
            case NodeKind::Constant:
                return node.value;
            case NodeKind::Ans:
                return context_.ans;  // R10: the last result, or 0
            case NodeKind::Variable:
                return value_of_variable(node);
            case NodeKind::Argument:  // only in the text of a function, so there is a frame
                return frame->call.x;
            case NodeKind::Negate: {
                Result<double> operand = value_of(*node.left, frame);
                if (!operand) return operand;
                return *operand == 0 ? 0.0 : -*operand;  // N6: never produce -0
            }
            case NodeKind::Call:
                return call_builtin(node, frame);
            case NodeKind::FunctionCall:
                return call_function(node, frame);
            case NodeKind::Add:
            case NodeKind::Subtract:
            case NodeKind::Multiply:
            case NodeKind::Divide:
            case NodeKind::Power: {
                Result<double> left = value_of(*node.left, frame);
                if (!left) return left;
                Result<double> right = value_of(*node.right, frame);
                if (!right) return right;
                return combine(node, *left, *right);
            }
        }
        return fail(ErrorKind::Syntax, "Unknown node", node.span);  // not reached
    }

    // The value of a variable (R11). parse() has checked the ones in the line itself, but not the
    // ones in the text of a function (S11).
    Result<double> value_of_variable(const Node& node) const {
        const auto found = context_.variables.find(node.variable);
        if (found == context_.variables.end()) {
            return fail(ErrorKind::Syntax,
                        unknown_variable_message(node.variable, context_.variables), node.span);
        }
        return found->second;
    }

    // The value of a call of a built-in function, such as root(8, 3).
    Result<double> call_builtin(const Node& call, const Frame* frame) {
        std::vector<double> values;  // the arguments, from left to right
        for (const NodePtr& argument : call.arguments) {
            Result<double> value = value_of(*argument, frame);
            if (!value) return value;
            values.push_back(*value);
        }
        const Result<double> result = apply_function(call, values, context_.angle_mode);
        if (!result) return result;
        return checked(*result, call.span);
    }

    // The value of a call such as Y1(2) (N18): the text of Y1, calculated with 2 for its x.
    Result<double> call_function(const Node& call, const Frame* frame) {
        const auto function = context_.functions.find(call.function);
        if (function == context_.functions.end()) {
            return fail(ErrorKind::Syntax, undefined_function_message(call.function), call.span);
        }
        for (const Frame* active = frame; active != nullptr; active = active->used_by) {
            if (active->call.digit == call.function) {
                return fail(ErrorKind::Circular, circular_reference(call.function, frame),
                            call.span);
            }
        }
        // The argument belongs to the text that the call is in, so its x is the x of `frame`. And
        // it is calculated before Y1 starts, so Y1(Y1(3)) is not a circular reference.
        const Result<double> x = value_of(*call.arguments.front(), frame);
        if (!x) return x;
        if (++function_calls_ > kMaxFunctionCalls) {
            return fail(ErrorKind::Limit,
                        std::format("Too much to calculate: functions are used more than {} times",
                                    kMaxFunctionCalls),
                        call.span);
        }

        const Frame inner{{call.function, *x}, frame};
        Result<double> value = value_of(*function->second.body, &inner);
        if (!value) {
            Error& error = value.error();
            if (error.kind == ErrorKind::Limit) {
                error.span = call.span;  // it is about the whole calculation: mark the call
            } else if (!error.in_function) {
                error.in_function = inner.call;  // the mistake is in the text of this function
            }
        }
        return value;
    }

    // The value of a binary operator, from the values of its operands.
    static Result<double> combine(const Node& node, double left, double right) {
        double result = 0;
        switch (node.kind) {
            case NodeKind::Add:
                result = left + right;
                break;
            case NodeKind::Subtract:
                result = left - right;
                break;
            case NodeKind::Multiply:
                result = left * right;
                break;
            case NodeKind::Divide:
                if (right == 0) {  // N3, including 0/0: point at the divisor
                    return fail(ErrorKind::DivideByZero, "Division by zero", node.right->span);
                }
                result = left / right;
                break;
            default: {  // Power: an error marks the whole power, such as (-8)^(1/3)
                const Result<double> raised = power(left, right, node.span);
                if (!raised) return raised;
                result = *raised;
                break;
            }
        }
        return checked(result, node.span);
    }

    const Context& context_;
    std::size_t depth_ = 0;           // levels of syntax trees being calculated right now
    std::size_t function_calls_ = 0;  // functions used so far
};

}  // namespace

Result<double> evaluate(const Node& node, const Context& context) {
    return Evaluator(context).value_of(node, nullptr);
}

Result<double> evaluate_function(char digit, double x, const Context& context,
                                 std::size_t& function_calls) {
    const NodePtr call = make_function_call(digit, make_number(x, {}), {});
    Evaluator evaluator(context);
    Result<double> value = evaluator.value_of(*call, nullptr);
    function_calls += evaluator.function_calls();
    return value;
}

Result<LineValue> evaluate_line(std::string_view input, const Context& context) {
    if (Result<void> length = check_length(input); !length) return std::unexpected(length.error());
    Result<Statement> statement = parse(input, context.variables, context.functions);
    if (!statement) return std::unexpected(statement.error());
    Result<double> value = evaluate(*statement->expression, context);
    if (!value) return std::unexpected(value.error());
    return LineValue{*value, statement->store_into, statement->as_fraction};
}

}  // namespace calc::expr
