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
    Argument,  // x in the text of a function, such as the x of Y1=x^2-2 (step 15)
    Negate,
    Add,
    Subtract,
    Multiply,
    Divide,
    Power,
    Call,         // of a built-in function, such as sqrt(2)
    FunctionCall  // of a function that the user defines, such as Y1(2) (step 15)
};

// One node of the syntax tree. A Number, a Constant, Ans, a Variable or an Argument has no
// children, Negate has one (left), the five binary operators (Add to Power) have two, and a
// Call or a FunctionCall has its arguments. Use the make_* functions below, which keep these
// rules, instead of filling in a Node by hand.
struct Node {
    NodeKind kind = NodeKind::Number;
    Span span;                             // the input text this node came from
    double value = 0;                      // Number, and Constant (the constant's value)
    const BuiltinInfo* builtin = nullptr;  // Constant and Call: its entry in builtins()
    char variable = 0;                     // Variable: its letter, such as 'A'
    char function = 0;                     // FunctionCall: the digit of its name, '1' for Y1
    std::unique_ptr<Node> left;            // Negate and binary operators
    std::unique_ptr<Node> right;           // binary operators only
    // Call: the arguments, in the order they are written. FunctionCall: the one argument.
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
// x in the text of a function: the value that the function is used with.
NodePtr make_argument(Span span);
NodePtr make_negate(NodePtr operand, Span span);
// `kind` must be Add, Subtract, Multiply, Divide or Power. The span covers both operands.
NodePtr make_binary(NodeKind kind, NodePtr left, NodePtr right);
// `function` must be a function, and `arguments` must hold as many as it takes.
NodePtr make_call(const BuiltinInfo& function, std::vector<NodePtr> arguments, Span span);
// The function Y1 to Y9 or Y0 that `digit` names ('1' for Y1), used with `argument`.
NodePtr make_function_call(char digit, NodePtr argument, Span span);

// Fully parenthesized text such as "(1 + (2 * 3))" or "(2 * sqrt((1 + 1)))". Tests use it to
// check precedence.
std::string to_string(const Node& node);

}  // namespace calc::expr
