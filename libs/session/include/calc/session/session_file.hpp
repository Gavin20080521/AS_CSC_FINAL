#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "calc/expr/display.hpp"
#include "calc/expr/functions.hpp"
#include "calc/expr/trig.hpp"
#include "calc/expr/variables.hpp"
#include "calc/graph/window.hpp"

namespace calc::session {

// One successful calculation: the expression as it was typed (without spaces or tabs at
// either end) and its result.
struct Entry {
    std::string input;
    double value = 0;

    bool operator==(const Entry&) const = default;  // exact comparison of the value
};

// Limits from docs/01-requirements.md, section 3.6.
inline constexpr std::size_t kMaxHistory = 100;          // beyond this, the oldest is dropped
inline constexpr std::uintmax_t kMaxFileSize = 1 << 20;  // 1 MiB; a larger file is damaged

// The text of a session file, version 2 (decision D14 in docs/02-architecture.md). For
// example, with <TAB> for a tab:
//
//   calc-session 2                           format name and version
//   mode<TAB>angle<TAB>deg<TAB>22dbea6f      the angle mode, only when it is degrees
//   mode<TAB>notation<TAB>sci<TAB>56d6d339   the display mode, only when it is not NORMAL
//   mode<TAB>decimals<TAB>2<TAB>1684620f     FLOAT: here SCI and FIX 2 (step 10)
//   window<TAB>-5<TAB>5<TAB>-3<TAB>3<TAB>6a65d833   the window of graphs, only when it is not
//                                            -10 to 10 (step 17): here x from -5 to 5, and y
//                                            from -3 to 3
//   var<TAB>A<TAB>7<TAB>3741e304             one line per variable: its letter and value
//   func<TAB>1<TAB>x^2-2<TAB>8239759f        one line per function (step 15): here Y1=x^2-2
//   entry<TAB>7<TAB>1+2*3->A<TAB>19ac5e38    one line per entry: its type, the exact result,
//   entry<TAB>9<TAB>(1+2)*3<TAB>8fd75cdc     the expression, and a checksum
//   end 8                                    the number of lines between the first and this
//                                            one, so that a file that was cut short is noticed
//
// Each line between the first and the last starts with its type ("mode", "window", "var", "func"
// or "entry") and ends with a tab and its checksum: the CRC-32 of everything before that tab, as
// 8 lowercase hexadecimal digits. Every line ends with '\n'. Results, the values of variables
// and the numbers of the window are written by expr::format_exact, so reading them back gives
// exactly the same double.
//
// A mode line is left out when its setting has the default value: radians, NORMAL, FLOAT. So
// a file without mode lines is in radians and NORMAL FLOAT, and the file of someone who never
// changes a mode is the same as before the modes existed; older versions of calc can still
// read it. The same goes for the window, for variables and for functions: there is a window line
// only for a window that is not the standard one, a var line only for a variable
// that has a value, A to Z, then a to z, and a func line only for a function that is defined,
// Y1 to Y9, then Y0.
std::string to_text(std::span<const Entry> entries, expr::AngleMode angle_mode,
                    expr::DisplayMode display_mode, const graph::Window& window,
                    const expr::Variables& variables, const expr::Functions& functions);

// The result of checking the text of a session file.
struct Parsed {
    // If the text is valid: all its entries. If not: only the entries on lines that passed
    // their own checks, in file order (":recover" keeps these).
    std::vector<Entry> entries;
    // The angle mode of the first angle mode line that passed its own checks, or radians if
    // there is none. Set even when the text is not valid, so that a file damaged elsewhere
    // does not switch calc to radians without the user noticing.
    expr::AngleMode angle_mode = expr::AngleMode::Radians;
    // The same for the display mode: its notation and decimals come from the first notation
    // line and the first decimals line that passed their own checks; NORMAL and FLOAT if there
    // is none.
    expr::DisplayMode display_mode{};
    // And for the window: the first window line that passed its own checks, or the standard one.
    graph::Window window{};
    // Like `entries`: if the text is valid, all its variables; if not, the ones on var lines
    // that passed their own checks (the first line for each letter).
    expr::Variables variables;
    // The same for the functions on func lines.
    expr::Functions functions;
    // The first problem found, such as "line 3: the checksum does not match". Nothing if
    // the whole text is valid.
    std::optional<std::string> problem;
};

// Checks the text strictly: the first and the last line, the line breaks, the number of
// lines, and each line on its own. Any problem makes the whole text invalid.
//
// Version 2: a line passes if its checksum matches, its type is known, and its fields are
// valid. A second mode line for the same setting, a second window line, a second var line for
// the same letter, or a second func line for the same function is a problem too.
// The expressions of the entries are not evaluated, and the text of a function only has to be
// one that calc accepts. So the check does not depend on how calc calculates (which angle
// mode, which values of variables).
//
// Version 1 ("calc-session 1", from before 2026-12-08) is still read: its lines are
// "<result><TAB><expression>" with no type and no checksum, and each expression is
// evaluated again and must give exactly the saved result. to_text always writes version 2.
Parsed parse_text(std::string_view text);

}  // namespace calc::session
