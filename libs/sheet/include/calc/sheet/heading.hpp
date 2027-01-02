#pragma once

#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "calc/sheet/formula.hpp"
#include "calc/sheet/reader.hpp"

namespace calc::sheet {

// What is written at the top of a column of a table (docs/07-mac-app.md, section 3, step 22): a
// name, a formula that says how to calculate the column, and what is only there for people to read.
//
//   heading           name   formula   note
//   v                 v
//   v (m/s), v/(m/s)  v                "(m/s)", "/(m/s)"
//   f(x), v^2         -      all of it
//   p = 1/u           p      1/u
//   1/u (1/cm)        -      1/u       "(1/cm)"
//   y Distance (m)    y                "Distance (m)"
struct Heading {
    std::string name{};     // what formulas call the column; "" if they cannot use it
    std::string formula{};  // mathematics: how the column is calculated, or for one with numbers
                            // that were typed, only what they are, as the T^2 of a pasted column
    std::string note{};
};

// Whether a text is only units: s, m/s^2, m s⁻¹, kg·m, °C, %, 10³ km. So t (s) is a name with a
// unit, but f(x) is a formula.
bool is_unit(std::string_view text);

// Reads a heading. `others` has the names of the other columns, `sheet` what the lines define.
// `typed` says whether the column has numbers that were typed; then no heading is a formula with
// a name in it that means something else, and u/v can be a name.
Heading read_heading(std::string_view text, bool typed, const std::set<std::string>& others,
                     const Names& sheet);

// The headings of a table as they are kept, so that every column has a name or a formula: x for a
// first column without one, y for the only other one, or else y1, y2 and so on; words such as
// "Drop height (m)" become a note after such a name. A column with the name of an earlier one gets
// a number: T1, T2, T3 if they are all new, or T2 if only this one is. `is_new` says which ones
// were just typed or pasted; `typed` is as above. One that was `read` before stays as it is.
struct ProperHeading {
    std::string text{};
    Heading heading{};  // the same, read beside the others
};
struct NewHeading {
    std::string text{};
    bool typed = false;
    bool is_new = true;
    std::optional<ProperHeading> read{};
};
std::vector<ProperHeading> proper_headings(const std::vector<NewHeading>& headings,
                                           const Names& sheet);

// Units as a textbook prints them: "(m/s²)" for "(m/s^2)", "s⁻¹" for "s^-1".
std::string with_raised_digits(std::string_view units);

// What is written at the end of an axis of the graph (step 24): t (s), v₀ [m/s], T² and f(x) with
// their letters as in a formula, and words such as Height (m) as they are.
Formula axis_name(std::string_view text);

}  // namespace calc::sheet
