#include "calc/expr/ast.hpp"

#include <cstddef>
#include <utility>

#include "calc/expr/number.hpp"

namespace calc::expr {

NodePtr make_number(double value, Span span) {
    auto node = std::make_unique<Node>();
    node->kind = NodeKind::Number;
    node->span = span;
    node->value = value;
    return node;
}

NodePtr make_constant(const BuiltinInfo& constant, Span span) {
    auto node = std::make_unique<Node>();
    node->kind = NodeKind::Constant;
    node->span = span;
    node->value = constant.value;
    node->builtin = &constant;
    return node;
}

NodePtr make_ans(Span span) {
    auto node = std::make_unique<Node>();
    node->kind = NodeKind::Ans;
    node->span = span;
    return node;
}

NodePtr make_variable(char name, Span span) {
    auto node = std::make_unique<Node>();
    node->kind = NodeKind::Variable;
    node->span = span;
    node->variable = name;
    return node;
}

NodePtr make_argument(Span span) {
    auto node = std::make_unique<Node>();
    node->kind = NodeKind::Argument;
    node->span = span;
    return node;
}

NodePtr make_negate(NodePtr operand, Span span) {
    auto node = std::make_unique<Node>();
    node->kind = NodeKind::Negate;
    node->span = span;
    node->left = std::move(operand);
    return node;
}

NodePtr make_binary(NodeKind kind, NodePtr left, NodePtr right) {
    auto node = std::make_unique<Node>();
    node->kind = kind;
    node->span = Span{left->span.begin, right->span.end};
    node->left = std::move(left);
    node->right = std::move(right);
    return node;
}

NodePtr make_call(const BuiltinInfo& function, std::vector<NodePtr> arguments, Span span) {
    auto node = std::make_unique<Node>();
    node->kind = NodeKind::Call;
    node->span = span;
    node->builtin = &function;
    node->arguments = std::move(arguments);
    return node;
}

NodePtr make_function_call(char digit, NodePtr argument, Span span) {
    auto node = std::make_unique<Node>();
    node->kind = NodeKind::FunctionCall;
    node->span = span;
    node->function = digit;
    node->arguments.push_back(std::move(argument));
    return node;
}

std::string to_string(const Node& node) {
    auto binary = [&](const char* op) {
        return "(" + to_string(*node.left) + " " + op + " " + to_string(*node.right) + ")";
    };
    switch (node.kind) {
        case NodeKind::Number:
            return format_exact(node.value);
        case NodeKind::Constant:
            return std::string(node.builtin->name);
        case NodeKind::Ans:
            return "Ans";
        case NodeKind::Variable:
            return std::string(1, node.variable);
        case NodeKind::Argument:
            return "x";
        case NodeKind::Negate:
            return "(-" + to_string(*node.left) + ")";
        case NodeKind::Add:
            return binary("+");
        case NodeKind::Subtract:
            return binary("-");
        case NodeKind::Multiply:
            return binary("*");
        case NodeKind::Divide:
            return binary("/");
        case NodeKind::Power:
            return binary("^");
        case NodeKind::Call: {
            std::string text = std::string(node.builtin->name) + "(";
            for (std::size_t i = 0; i < node.arguments.size(); ++i) {
                if (i > 0) text += ", ";
                text += to_string(*node.arguments[i]);
            }
            return text + ")";
        }
        case NodeKind::FunctionCall:
            return std::string("Y") + node.function + "(" + to_string(*node.arguments[0]) + ")";
    }
    return "?";  // not reached: the switch above handles every NodeKind
}

}  // namespace calc::expr
