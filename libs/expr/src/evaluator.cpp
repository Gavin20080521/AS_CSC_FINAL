#include "calc/expr/evaluator.hpp"

#include <cmath>
#include <format>

#include "calc/expr/limits.hpp"
#include "calc/expr/parser.hpp"

namespace calc::expr {

Result<double> evaluate(const Node& node) {
    switch (node.kind) {
        case NodeKind::Number:
            return node.value;
        case NodeKind::Negate: {
            Result<double> operand = evaluate(*node.left);
            if (!operand) return operand;
            return *operand == 0 ? 0.0 : -*operand;  // N6: never produce -0
        }
        case NodeKind::Add:
        case NodeKind::Subtract:
        case NodeKind::Multiply:
        case NodeKind::Divide: {
            Result<double> left = evaluate(*node.left);
            if (!left) return left;
            Result<double> right = evaluate(*node.right);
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
                default:                // Divide
                    if (*right == 0) {  // N3, including 0/0: point at the divisor
                        return fail(ErrorKind::DivideByZero, "Division by zero", node.right->span);
                    }
                    result = *left / *right;
                    break;
            }
            // Both operands are finite (every successful result is), and 0/0 was caught
            // above, so a non-finite result can only mean overflow (N4).
            if (!std::isfinite(result)) {
                return fail(ErrorKind::Overflow, "Overflow: the result is too large", node.span);
            }
            return result == 0 ? 0.0 : result;  // N6
        }
    }
    return fail(ErrorKind::Syntax, "Unknown node", node.span);  // not reached
}

Result<double> evaluate_text(std::string_view input) {
    if (input.size() > kMaxInputLength) {
        return fail(ErrorKind::Limit,
                    std::format("Input is too long: {} characters (the limit is {})", input.size(),
                                kMaxInputLength),
                    Span{kMaxInputLength, input.size()});
    }
    Result<NodePtr> tree = parse(input);
    if (!tree) return std::unexpected(tree.error());
    return evaluate(**tree);
}

}  // namespace calc::expr
