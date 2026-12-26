#pragma once

#include <cstddef>
#include <vector>

namespace calc::stats {

// What a step of a model calculates.
enum class Operation {
    Number,   // `value`
    Input,    // the x of m x + b: the input `first` of a sample
    Unknown,  // the m and the b, which a fit looks for: the unknown number `first`
    // The others work on the results of the steps `first` and `second`, which come before them.
    Negate,
    Add,
    Subtract,
    Multiply,
    Divide,
    Power,
    OddPower,  // x^(1/3), which is -|x|^(1/3) for x < 0. The exponent is a Number
    Exp,
    Ln,
    Sqrt,
    Sin,  // angles are in radians
    Cos,
    Tan,
    Asin,
    Acos,
    Atan,
    Abs
};

struct Step {
    Operation operation = Operation::Number;
    std::size_t first = 0;
    std::size_t second = 0;
    double value = 0;

    bool operator==(const Step&) const = default;
};

// A formula with unknown numbers, such as m x + b, as the steps that calculate it. The value of the
// last step is that of the formula.
class Model {
  public:
    // Each of these adds a step and gives its place, for the steps that use it. An input and an
    // unknown number have only one step each, however often they are asked for.
    std::size_t number(double value);
    std::size_t input(std::size_t k);
    std::size_t unknown(std::size_t k);
    std::size_t add(Operation operation, std::size_t first, std::size_t second = 0);

    // Replaces an unknown number by a known one.
    void set(std::size_t unknown, double value);

    const std::vector<Step>& steps() const { return steps_; }
    std::size_t inputs() const { return inputs_; }      // how many each sample has
    std::size_t unknowns() const { return unknowns_; }  // how many there are to find

    bool operator==(const Model&) const = default;

  private:
    std::size_t only_one(Operation operation, std::size_t k);

    std::vector<Step> steps_;
    std::size_t inputs_ = 0;
    std::size_t unknowns_ = 0;
};

// Whether an operation has a second operand.
constexpr bool has_two_operands(Operation operation) {
    switch (operation) {
        case Operation::Add:
        case Operation::Subtract:
        case Operation::Multiply:
        case Operation::Divide:
        case Operation::Power:
        case Operation::OddPower:
            return true;
        default:
            return false;
    }
}
constexpr bool has_operands(Operation operation) {
    return operation != Operation::Number && operation != Operation::Input &&
           operation != Operation::Unknown;
}

}  // namespace calc::stats
