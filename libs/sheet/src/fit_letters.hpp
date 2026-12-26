#pragma once

// Only for the files of this library.

#include <cstddef>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "calc/expr/trig.hpp"
#include "calc/sheet/evaluator.hpp"
#include "calc/sheet/problem.hpp"
#include "table_names.hpp"

namespace calc::sheet {

// Finds the u and the a with which v = u + a t fits the rows of a table best (fit_line.hpp), with
// calc_stats. That library knows nothing about lines, columns and names; what it is asked, and what
// its answer means for the user, is here.

// The two sides are ready to calculate (evaluator.hpp): the first column of the table is their
// parameter, the others are columns, and so are the letters, behind those of the table.
struct FitQuestion {
    Prepared left{};
    Prepared right{};
    std::vector<std::span<const double>> columns{};  // of the table; empty if it is not used
    std::vector<std::string> titles{};               // of the columns, for the messages
    std::vector<NamelessColumn> nameless{};
    std::vector<std::string> letters{};
    expr::AngleMode angle_mode = expr::AngleMode::Radians;
    // y = a b^x, a e^(k x) and a x^n are fitted to ln y, as on a TI-84 and in Excel: then ln y is a
    // straight line. Not if the user wants y itself.
    bool itself = false;
};

struct FitAnswer {
    std::vector<double> letters{};  // their values
    std::size_t points = 0;         // the rows that it goes by
    // 1 − R² (calc/stats/fit.hpp), which says more than R² if that is almost 1.
    double unexplained = std::numeric_limits<double>::quiet_NaN();
    std::optional<double> r{};  // of a straight line
    bool of_ln = false;         // whether ln y was fitted
    bool has_choice = false;    // whether both ln y and y itself can be fitted
    std::vector<std::string> notes{};
    Problem problem{};  // why there are no values
    // If this is not a formula for these points, why, in a word or two: "needs t > 0", "no S
    // shape". There can be values all the same.
    std::string unsuitable{};
};
FitAnswer find_letters(const FitQuestion& question);

}  // namespace calc::sheet
