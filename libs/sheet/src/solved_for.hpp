#pragma once

// The y of an equation such as 2x + y = 5, whose curve is that of y = 5 - 2x (step 23). Only for
// the code of calc_sheet.

#include <expected>
#include <string_view>

#include "calc/sheet/expression.hpp"

namespace calc::sheet {

// Why solved_for() finds nothing.
struct NotSolvedFor {
    enum class Reason {
        NotLinear,  // the variable is squared, below a fraction line, in a function and so on
        Cancels,    // it is on both sides, and falls out
        TooLong
    };
    Reason reason = Reason::NotLinear;
    const Expression* part = nullptr;  // NotLinear: the y^2 of x^2 + y^2 = 25
};

// What the variable `name` is, if `left` = `right`, written as simply as a textbook would: 5 - 2x
// for the y of 2x + y = 5, and 6/x for that of x y = 6. The variable must be there only to the
// first power. The expressions are as read, with names.
std::expected<ExpressionPtr, NotSolvedFor> solved_for(std::string_view name,
                                                      const ExpressionPtr& left,
                                                      const ExpressionPtr& right);

}  // namespace calc::sheet
