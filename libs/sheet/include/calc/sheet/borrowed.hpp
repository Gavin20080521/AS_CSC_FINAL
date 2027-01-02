#pragma once

#include <cstddef>
#include <string>
#include <vector>

#include "calc/expr/trig.hpp"
#include "calc/sheet/sheet.hpp"
#include "calc/sheet/table.hpp"

namespace calc::sheet {

// The small window of the app has a sheet of its own (docs/07-mac-app.md, section 3, step 24). If a
// line there uses a name that only the sheet in the large window has, a button takes over the lines
// that say what it is.

// A line that says what a name is, for another sheet.
struct LentLine {
    std::string text{};                // "h(t) = v0 t - 4.9t^2"
    std::vector<std::string> names{};  // what it defines, "h"; or "y" for y = x^2
    std::vector<std::string> needs{};  // the names in it that others of the lines define: "v0"
    bool function = false;
};

// Those of a sheet that have a value, in their order. What only a table says becomes a line too: a
// column is a list, "v = [2.1, 4, 5.9]", and what a fit found are numbers and a function,
// "a = 1.936848485" and "v(t) = 0.307 + 1.94t". Lines that go on from Ans are left out.
std::vector<LentLine> lent_lines(const Sheet& sheet);

// What a line misses: the h of h(2), and what h needs itself.
struct Borrowed {
    std::vector<std::string> texts{};  // none for most lines
    // The line above which they go. That is the line itself, or one further up if an Ans below
    // would be the result of one of them otherwise.
    std::size_t place = 0;
};

// What each line of a sheet takes over, so that it has all its names. Nothing if it misses nothing,
// or nothing that `lent` has. h(t) = 0 says what h is if nothing else does, but below the other h
// it is an equation, which is most likely what was meant; so it misses that line as well.
//
// No line is taken that would mean something else here, because the sheet has another v0.
//
// `tables` and `angle_mode` are those that the sheet was made with.
std::vector<Borrowed> borrowed_lines(const Sheet& sheet, const std::vector<PlacedTable>& tables,
                                     expr::AngleMode angle_mode, const std::vector<LentLine>& lent);

}  // namespace calc::sheet
