#include "calc/expr/evaluator.hpp"

#include <cstddef>
#include <format>
#include <string>
#include <vector>

#include "calc/expr/arithmetic.hpp"
#include "calc/expr/limits.hpp"
#include "calc/expr/parser.hpp"

namespace calc::expr {
namespace {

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
                return apply_operator(node.kind, *left, *right, node.span, node.right->span);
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
        std::vector<ArgumentValue> arguments;  // from left to right
        for (const NodePtr& argument : call.arguments) {
            Result<double> value = value_of(*argument, frame);
            if (!value) return value;
            arguments.push_back({*value, argument->span});
        }
        return apply_builtin(call.builtin->id, arguments, call.span, context_.angle_mode);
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
