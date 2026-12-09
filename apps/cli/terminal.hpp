#pragma once

// Line editing in a real terminal: the POSIX part (docs/04-first-loop.md, section 3.8).
// Switches the terminal to raw mode while a line is typed, reads the keys from standard input
// and writes what LineReader (line_editor.hpp) draws to standard output.

#include <optional>
#include <ostream>
#include <string>
#include <string_view>
#include <vector>

#include "line_editor.hpp"
#include "repl.hpp"

namespace calc::cli {

// The lines typed in a terminal, with line editing. Only for when standard input and standard
// output are both a terminal (main.cpp checks).
class TerminalLines : public LineSource {
  public:
    // `history`: the expressions restored from the session file, oldest first; Up starts
    // with the newest.
    TerminalLines(std::ostream& out, std::vector<std::string> history);

    std::optional<InputLine> next_line() override;

  private:
    void write(std::string_view bytes);

    std::ostream& out_;
    LineReader reader_;
};

}  // namespace calc::cli
