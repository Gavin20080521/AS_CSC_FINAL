#include "calc/expr/ast.hpp"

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

std::string to_string(const Node& node) {
    auto binary = [&](const char* op) {
        return "(" + to_string(*node.left) + " " + op + " " + to_string(*node.right) + ")";
    };
    switch (node.kind) {
        case NodeKind::Number:
            return format_exact(node.value);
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
    }
    return "?";  // not reached: the switch above handles every NodeKind
}

}  // namespace calc::expr
