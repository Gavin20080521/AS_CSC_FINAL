#pragma once

// Systems of equations such as 2x + y = 5, x - y = 1, where each unknown is only to the first power
// (step 23). Only for the code of calc_sheet.

#include <cstddef>
#include <span>
#include <string>
#include <vector>

#include "calc/sheet/exact.hpp"
#include "linear_form.hpp"

namespace calc::sheet {

struct SystemSolution {
    enum class Outcome {
        One,  // each unknown is a number
        None,
        Many,        // some unknowns can be any number, and the others depend on them: x = 2 - y
        NotAccurate  // the equations are so much alike that nobody knows
    };
    struct Unknown {
        std::size_t index = 0;  // which one it is
        LinearForm value{};     // of the unknowns that can be any number; for One, just a number
    };
    Outcome outcome = Outcome::None;
    std::vector<Unknown> unknowns{};  // those that cannot be any number
};

// Each equation says that such a form is 0. If there are many solutions, the last unknowns are the
// ones that can be any number.
SystemSolution solve_system(std::span<const LinearForm> equations, std::size_t unknowns);

// "x = 2" and "y = 1", or for many solutions "x = 2 - y". With `decimal`, only decimals.
std::vector<ShownValue> system_rows(const SystemSolution& solution,
                                    std::span<const std::string> names, bool decimal);

}  // namespace calc::sheet
