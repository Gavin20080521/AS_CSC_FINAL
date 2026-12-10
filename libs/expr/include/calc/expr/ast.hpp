#pragma once

#include <memory>
#include <string>

#include "calc/expr/error.hpp"

namespace calc::expr {

enum class NodeKind { Number, Negate, Add, Subtract, Multiply, Divide, Power };

// One node of the syntax tree. A Number has no children, Negate has one (left),
// and the five binary operators (Add to Power) have two. Use the make_* functions below, which
// keep these rules, instead of filling in a Node by hand.
struct Node {
    NodeKind kind = NodeKind::Number;
    Span span;                    // the input text this node came from
    double value = 0;             // Number only
    std::unique_ptr<Node> left;   // Negate and binary operators
    std::unique_ptr<Node> right;  // binary operators only
};

using NodePtr = std::unique_ptr<Node>;

NodePtr make_number(double value, Span span);
NodePtr make_negate(NodePtr operand, Span span);
// `kind` must be Add, Subtract, Multiply, Divide or Power. The span covers both operands.
NodePtr make_binary(NodeKind kind, NodePtr left, NodePtr right);

// Fully parenthesized text such as "(1 + (2 * 3))". Tests use it to check precedence.
std::string to_string(const Node& node);

}  // namespace calc::expr
