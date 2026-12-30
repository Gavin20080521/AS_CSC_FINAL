#pragma once

// Only for the files of this library.

#include <cstddef>
#include <expected>
#include <optional>
#include <span>
#include <vector>

#include "calc/sheet/expression.hpp"
#include "calc/sheet/problem.hpp"
#include "calc/sheet/reader.hpp"
#include "table_names.hpp"

namespace calc::sheet {

// Which columns of tables the names in an expression mean (docs/07-mac-app.md, section 3, step 23).
// The v of mean(v) is all of a column v; and in a line, so is that of v/2. In the formula of a
// column and in a fit, v/2 is calculated row by row instead.

struct ListPlaces {
    std::span<const TableNames> tables{};
    // The columns without a name of each of them, or nothing.
    std::span<const std::vector<NamelessColumn>> nameless{};
    const Names* names = nullptr;  // what the lines define
    // Where the expression is: the nearest table above it comes first, then those below.
    std::size_t line = 0;
    // For the formula of a column and for a fit: its table. The parameter is the first column then.
    std::optional<std::size_t> own{};
    // Whether the x of mean(x) can be a column x. Not in f(x) = x - mean(x), whose x is its own.
    bool x_is_column = true;
};

// The expression, with a NamedList for each name of a column inside a function of lists such as
// mean(v - 2), and for the v of v[2]. An error if no table has all of the columns of one of them.
std::expected<ExpressionPtr, Problem> with_lists(const ExpressionPtr& e, const ListPlaces& places);

// The same for all the other names of a line such as v/2 or v - mean(v), after with_lists(). x and
// y are the axes there, and no columns.
std::expected<ExpressionPtr, Problem> with_lists_outside(const ExpressionPtr& e,
                                                         const ListPlaces& places);

}  // namespace calc::sheet
