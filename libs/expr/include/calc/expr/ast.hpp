#pragma once

#include <memory>
#include <string>
#include <vector>

#include "calc/expr/builtins.hpp"
#include "calc/expr/error.hpp"

namespace calc::expr {

enum class NodeKind {
    Number,
    Constant,
    Ans,
    Variable,
    Negate,
    Add,
    Subtract,
    Multiply,
    Divide,
    Power,
    Call
};

// One node of the syntax tree. A Number, a Constant, Ans or a Variable has no children, Negate
// has one (left), the five binary operators (Add to Power) have two, and a Call has its
// arguments. Use the make_* functions below, which keep these rules, instead of filling in a
// Node by hand.
struct Node {
    NodeKind kind = NodeKind::Number;
    Span span;                             // the input text this node came from
    double value = 0;                      // Number, and Constant (the constant's value)
    const BuiltinInfo* builtin = nullptr;  // Constant and Call: its entry in builtins()
    char variable = 0;                     // Variable: its letter, such as 'A'
    std::unique_ptr<Node> left;            // Negate and binary operators
    std::unique_ptr<Node> right;           // binary operators only
    // Call only: the arguments, in the order they are written.
    std::vector<std::unique_ptr<Node>> arguments;
};

using NodePtr = std::unique_ptr<Node>;

NodePtr make_number(double value, Span span);
// `constant` must be a constant, such as pi (BuiltinInfo::arguments is 0).
NodePtr make_constant(const BuiltinInfo& constant, Span span);
// Ans: its value is not known until the tree is evaluated (R10).
NodePtr make_ans(Span span);
// A variable, such as A (R11). Like Ans, its value comes from the Context when the tree is
// evaluated.
NodePtr make_variable(char name, Span span);
NodePtr make_negate(NodePtr operand, Span span);
// `kind` must be Add, Subtract, Multiply, Divide or Power. The span covers both operands.
NodePtr make_binary(NodeKind kind, NodePtr left, NodePtr right);
// `function` must be a function, and `arguments` must hold as many as it takes.
NodePtr make_call(const BuiltinInfo& function, std::vector<NodePtr> arguments, Span span);

// Fully parenthesized text such as "(1 + (2 * 3))" or "(2 * sqrt((1 + 1)))". Tests use it to
// check precedence.
std::string to_string(const Node& node);

}  // namespace calc::expr
