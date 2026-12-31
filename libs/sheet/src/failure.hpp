#pragma once

// Why an expression has no value: which operation in it has none, and what to say about that. For
// the two evaluators, of real numbers (evaluator.cpp) and of complex ones (complex_evaluator.cpp).

#include <array>
#include <string>
#include <string_view>

#include "calc/expr/error.hpp"
#include "calc/expr/trig.hpp"
#include "calc/sheet/complex.hpp"
#include "calc/sheet/expression.hpp"
#include "calc/sheet/special.hpp"

namespace calc::sheet {

// Where a calculation has ended without a value. A curve can have thousands of them, so this is
// quick to note, and the message is only made when somebody wants to read it.
struct Failure {
    expr::ErrorKind kind{};
    const Expression* operation = nullptr;  // the one without a value
    // of a root such as x^(3/2): x and 2
    std::array<double, kMostSpecialParts> operands{};
    // Only for complex numbers: `operands` are not all of them, but the real parts.
    bool complex = false;
    // Instead of `operation`: a part that has to be a real number, and its value, which is none.
    const Expression* not_real = nullptr;
    Complex value{};
    // If that is in a function of the sheet: the innermost call around it, and the x of its
    // function; and the outermost call, which is in the line itself.
    const Expression* function = nullptr;
    Complex x{};
    const Expression* call = nullptr;

    void set(const Expression& at, expr::ErrorKind why, double left, double right = 0) {
        operation = &at;
        kind = why;
        operands = {left, right};
    }
    // That there is no value in the function that is called here
    void leave(const Expression& at, const Complex& argument) {
        if (function == nullptr) {
            function = &at;
            x = argument;
        }
        call = &at;
    }
};

// What is wrong with the operation that has no value, and which part of it is.
struct Reason {
    std::string message{};
    const Expression* part = nullptr;
};
Reason reason_of(const Failure& failure, expr::ErrorKind kind, expr::AngleMode angle_mode);

// The expression in a sentence: "2 − 5". "" if it is just a number, which the line shows itself, or
// if it is long, or has a number that was calculated, which has no digits of its own.
std::string text_of_part(const Expression& part);

}  // namespace calc::sheet
