#pragma once

// Only for the files of this library.

#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "calc/sheet/expression.hpp"
#include "calc/sheet/problem.hpp"
#include "calc/sheet/reader.hpp"
#include "table_names.hpp"

namespace calc::sheet {

// Lines such as v = u + a t, where v and t are columns of a table and nothing says what u and a
// are: they look for the u and the a with which the formula fits the table best
// (docs/07-mac-app.md, section 3, step 22). This finds out which lines do, and reads them. What the
// numbers are is in fit_letters.hpp.

struct FitLine {
    std::size_t table = 0;  // its index
    // What the words of the line mean: the names of the sheet and of the columns, and its letters.
    Names names{};
    std::string parameter{};           // the name of the first column
    std::vector<Token> left_tokens{};  // what is before the sign, and behind it
    std::vector<Token> right_tokens{};
    std::vector<std::string> letters{};      // what it looks for, in the order of the line
    bool tilde = false;                      // y ~ m x + b, not y = m x + b
    std::vector<NamelessColumn> nameless{};  // of the table
    // Its two sides, where the first column is the parameter. Null if there is a problem.
    ExpressionPtr left{};
    ExpressionPtr right{};
    // The column that the left side is, as in v = … and v(t) = …, or as in T^2 = … if a column has
    // that formula at its top. Nothing for others, such as 1/v.
    std::optional<std::size_t> left_column{};
    bool called = false;  // v(t) = …
    // The column whose values the curve of the line has: the one on the left; or if there is none,
    // the only one that the line uses besides the first, as T in T^2 = k L. Nothing if there are
    // more: then the graph cannot show a curve.
    std::optional<std::size_t> target{};
    std::optional<Problem> problem{};
};

// Whether the left side of a line has a word with the name of a column in it. Only then
// read_fit_line() has to look at the line.
bool can_be_fit(std::span<const Token> tokens, std::span<const TableNames> tables);

// Reads line `line`, whose text is `text`, if it fits a formula to a table. `names` are those that
// the other lines define, but not what such lines look for, and `functions` the columns for which
// others have a formula: v can be called in s = v(t) t + c. If more than one table has the columns,
// it is the nearest one above the line, or else below.
std::optional<FitLine> read_fit_line(std::string_view text, std::size_t line, const Names& names,
                                     const std::vector<std::string>& functions,
                                     std::span<const TableNames> tables);

}  // namespace calc::sheet
