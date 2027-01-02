#pragma once

#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "calc/sheet/editor.hpp"
#include "calc/sheet/sheet.hpp"

namespace calc::sheet {

// A name that the letters before the cursor can become (docs/07-mac-app.md, section 3, step 21):
// for "ra" the radius that another line defines, and for "sq" the square root.
struct Completion {
    std::string name{};    // as the list shows it: "radius", "√"
    std::string detail{};  // beside it: "3.7", "x^2-2", "Square root"
    // The line that defines it. Nothing for a name that every sheet knows.
    std::optional<std::size_t> line{};
    // How it is typed after the letters that are there: ⌫ this often, then these keys, and ← if
    // the last one is a ) and the cursor belongs before it.
    std::size_t erase = 0;
    std::vector<std::string> keys{};
    bool step_back = false;
};

struct Completions {
    std::vector<Completion> names{};
    Place start{};  // where the letters begin
};

// The names for the letters before the cursor of `editor`, which has line `line` of the sheet: at
// most five, first those that the sheet defines, from top to bottom. None if there is only one
// letter, and none if the letters mean something already: a name that is complete, or a and c in
// b^2-4ac if these have values.
Completions completions(const Sheet& sheet, std::size_t line, const Editor& editor);

// Types a name of that list. The cursor is in its parentheses then, or in its box, if it is a
// function. False if the line is full; then nothing has changed.
bool complete(Editor& editor, const Completion& completion);

// Types a name that has a key of its own (Editor::type_name): "x", or a function with its (, as
// "sin(", or "∫". What is selected goes into its parentheses, and what is behind the cursor stays
// behind them. Behind a number, "nCr(" is the nCr of 10 nCr 3. False if the line is full; then
// nothing has changed.
bool type_name(Editor& editor, std::string_view name);

// Types a distribution that has a key of its own: N( behind X ~. In an empty line, and behind an X
// that nothing defines, what has to be before it comes too: X ~ N(. The cursor is in its
// parentheses then. False if it means nothing where the cursor is, or if the line is full; then
// nothing has changed. The editor has line `line` of the sheet, or a new one if the sheet has no
// such line.
bool type_distribution(Editor& editor, const Sheet& sheet, std::size_t line,
                       stats::DistributionKind kind);

// A name that every sheet knows. It is offered while one types, and the keypad has it too.
struct KnownName {
    std::string_view typed;   // "sin", "sqrt"
    std::string_view shown;   // "sin", "√"
    std::string_view detail;  // "Sine", "Square root"
    // √, root and ∫ have boxes instead, and Ans, ° and ! take nothing.
    bool takes_parentheses = false;
};
// Without the functions of a TI-84 for distributions, such as normalcdf: they are read and offered,
// but the keypad has X ~ N( ) and P( ) for the same.
std::span<const KnownName> known_names();

}  // namespace calc::sheet
