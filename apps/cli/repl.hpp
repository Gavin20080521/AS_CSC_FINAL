#pragma once

#include <cstddef>
#include <filesystem>
#include <iosfwd>
#include <optional>
#include <string>
#include <string_view>

#include "calc/expr/error.hpp"
#include "calc/session/session.hpp"
#include "open_file.hpp"

namespace calc::cli {

struct InputLine {
    std::string text;        // the line without its line break; at most `limit` bytes are kept
    std::size_t length = 0;  // the full length of the line, which can exceed text.size()
};

// Reads the next line from `in`. Keeps at most `limit` bytes, so one huge line cannot use
// unbounded memory; the rest of the line is only counted. Removes a trailing '\r' (from
// Windows line endings). Returns std::nullopt at the end of the input.
std::optional<InputLine> read_line(std::istream& in, std::size_t limit);

// The two lines printed under an error message: the input, and ^ marks under the part of
// it that the error is about, one for each column it takes on the screen (char_width in
// line_editor.hpp). Tabs are copied so that the marks line up in a terminal.
std::string error_marker(std::string_view input, expr::Span span);

// Prints an error in `input`, with a mark under the place it is about. If the mistake is not in
// the input itself but in a function that it uses (N18), the message says in which one and for
// which x, and the mark is under the place in the definition of that function.
void print_error(std::ostream& out, std::string_view input, const expr::Error& error,
                 const session::Session& session);

// Prints the mistake in a function that keeps it out of a table or a graph (Column::error in
// calc/graph/table.hpp), as for a line to calculate.
void print_function_error(std::ostream& out, char digit, const expr::Error& error,
                          const session::Session& session);

// The x that a function is used with, in a message or a table: in the notation in use, but never
// rounded by FIX. An x of 0.004 that is shown as 0.00 would not explain anything.
std::string x_text(double x, const session::Session& session);

// What :funcs and :table say when no function is defined.
inline constexpr std::string_view kNoFunctions =
    "No functions yet. Define one with =, as in Y1=x^2-2.\n";

// Where the loop gets its lines: from a stream such as a file or a pipe (read_line), or from
// a terminal with line editing (TerminalLines, terminal.hpp).
class LineSource {
  public:
    virtual ~LineSource() = default;
    // The next line, or std::nullopt at the end of the input.
    virtual std::optional<InputLine> next_line() = 0;
};

struct Options {
    // Print "> " before reading each line. For input typed in a terminal without line
    // editing; TerminalLines draws the prompt itself.
    bool show_prompt = false;
    // Print "> " and each line after reading it, so that output from a file reads like a
    // terminal session. A line over the length limit is printed only up to the limit.
    bool echo_input = false;
    // The user's home folder (the HOME environment variable). Messages show a path inside it
    // with "~" in its place, for example ~/.local/share/calc/session.txt. Empty: paths are
    // shown as they are.
    std::string home;
    // The folder for the picture and the page of :graph (graph_page.hpp); empty if there is none.
    std::filesystem::path graph_folder;
    // How to show the page to the user. Empty when nobody is at a terminal: then :graph only
    // writes the picture.
    OpenFile open_file;
};

// Runs the read-evaluate-print loop until :quit or the end of the input. Calculations go
// through `session`, which keeps the history and saves it. Returns the process exit code.
int run_repl(LineSource& lines, std::ostream& out, session::Session& session,
             const Options& options);

// The same, with the lines read from `in` by read_line.
int run_repl(std::istream& in, std::ostream& out, session::Session& session,
             const Options& options);

}  // namespace calc::cli
