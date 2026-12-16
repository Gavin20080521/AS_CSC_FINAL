#pragma once

#include <iosfwd>
#include <string_view>

#include "calc/session/session.hpp"

namespace calc::cli {

// :table (step 16; rules T1 to T4 in docs/01-requirements.md, section 3.9): the values of
// functions for many x, like the TABLE screen of a TI-84. `command` is the whole line, such as
// ":table Y1 Y2 from -2 to 2 step 0.5". Every part after ":table" can be left out: then the table
// has all functions, starts at 0, has 11 rows, or goes in steps of 1.
//
// A table is not a calculation: Ans and the history stay the same, and nothing is saved.
void table_command(std::ostream& out, const session::Session& session, std::string_view command);

}  // namespace calc::cli
