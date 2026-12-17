#pragma once

// Reading the commands that name functions and numbers: :table, :graph and :window. Every piece of
// a command knows where it starts, so that a message can mark the place in the whole command.

#include <cstddef>
#include <string>
#include <string_view>

#include "calc/expr/error.hpp"
#include "calc/expr/evaluator.hpp"

namespace calc::cli {

// A piece of a command, and where it starts in it.
struct Part {
    std::size_t begin = 0;
    std::string_view text;

    expr::Span span() const { return {begin, begin + text.size()}; }
};

// The piece of `command` between `begin` and `end`, without the spaces around it.
Part piece(std::string_view command, std::size_t begin, std::size_t end);

// The functions that are named between `begin` and `end`, such as "Y1 Y2" or "y1,y2", as their
// digits: "12". Each one counts once, and each must be in `functions`. If none is named, all of
// them. `example` is a correct command, for the message about anything else.
expr::Result<std::string> read_functions(std::string_view command, std::size_t begin,
                                         std::size_t end, const expr::Functions& functions,
                                         std::string_view example);

// The value of an expression in a command, such as 2pi: calculated like a line of its own, also
// with the ')' that are missing at its end (S4). It cannot end with -> or >Frac. An error marks
// the place in the command.
expr::Result<double> read_number(const Part& number, const expr::Context& context);

}  // namespace calc::cli
