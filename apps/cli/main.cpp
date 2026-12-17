#include <cstddef>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#if defined(_WIN32)
#include <io.h>
#else
#include <unistd.h>
#endif

#include "calc/session/session.hpp"
#include "open_file.hpp"
#include "repl.hpp"
#include "session_path.hpp"
#include "terminal.hpp"

namespace {

constexpr std::string_view kUsage =
    "Usage: calc [--session FILE] [--echo] [--help]\n"
    "Reads arithmetic expressions, one per line, and prints their values.\n"
    "Successful calculations are saved in FILE and restored the next time the program\n"
    "starts. The default FILE is ~/.local/share/calc/session.txt, the same file in every\n"
    "folder ($XDG_DATA_HOME/calc/session.txt when XDG_DATA_HOME is set).\n"
    "With --echo, input from a file or a pipe is printed after a \"> \" prompt, line by\n"
    "line, so that the output reads like the same input typed in a terminal.\n";

bool input_is_terminal() {
#if defined(_WIN32)
    return _isatty(0) != 0;
#else
    return isatty(STDIN_FILENO) != 0;
#endif
}

bool output_is_terminal() {
#if defined(_WIN32)
    return _isatty(1) != 0;
#else
    return isatty(STDOUT_FILENO) != 0;
#endif
}

// The value of the environment variable `name`, or "" when it is not set.
std::string_view environment(const char* name) {
    const char* value = std::getenv(name);
    return value == nullptr ? std::string_view() : std::string_view(value);
}

// Line editing needs a person at a terminal: input from the keyboard, output on the screen,
// and a terminal that understands escape sequences. TERM=dumb says it does not (as in the
// Emacs shell, for example).
bool use_line_editing() {
#if defined(_WIN32)
    return false;
#else
    return input_is_terminal() && output_is_terminal() && environment("TERM") != "dumb";
#endif
}

}  // namespace

int main(int argc, char* argv[]) {
    const std::span<char*> args(argv, static_cast<std::size_t>(argc));
    std::optional<std::filesystem::path> session_file;  // set by --session
    bool echo = false;
    for (std::size_t i = 1; i < args.size(); ++i) {
        const std::string_view arg = args[i];
        if (arg == "--help" || arg == "-h") {
            std::cout << kUsage;
            return 0;
        }
        if (arg == "--echo") {
            echo = true;
            continue;
        }
        if (arg == "--session") {
            if (i + 1 == args.size() || std::string_view(args[i + 1]).empty()) {
                std::cerr << "calc: --session needs a file name\n" << kUsage;
                return 2;
            }
            session_file = args[++i];
            continue;
        }
        std::cerr << "calc: unknown option '" << arg << "'\n" << kUsage;
        return 2;
    }

    const std::string_view home = environment("HOME");
    auto path = calc::cli::default_session_path(home, environment("XDG_DATA_HOME"));
    calc::cli::Options options;
    // Graphs go to the same folder, also with --session: the last one is not worth a place of
    // its own for each session.
    if (path) options.graph_folder = path->parent_path();
    if (!session_file) {
        // No --session: the user's own file, the same one whichever folder calc runs in.
        if (!path) {
            std::cerr << "calc: " << path.error()
                      << ", so there is no default session file; use --session FILE\n";
            return 2;
        }
        session_file = std::move(*path);
        // Create its folder the first time. If that fails, Session::open() cannot take the
        // lock in that folder either, so calc only calculates and says so; this line says why.
        std::error_code error;
        std::filesystem::create_directories(session_file->parent_path(), error);
        if (error) {
            std::cerr << "calc: cannot create the folder '"
                      << calc::cli::display_path(session_file->parent_path(), home)
                      << "': " << error.message() << '\n';
        }
    }

    // Reads the session file, if there is one. Nothing is written until a calculation.
    calc::session::Session session = calc::session::Session::open(*session_file);
    const bool editing = use_line_editing();
    // Show the "> " prompt only when a person is typing, not when input comes from a file.
    // With line editing, TerminalLines draws the prompt itself.
    options.show_prompt = input_is_terminal() && !editing;
    // In a terminal, what is typed is on the screen already, so --echo has nothing to add.
    options.echo_input = echo && !input_is_terminal();
    options.home = std::string(home);  // messages show this folder as ~
    // Only someone at a terminal wants the browser to open.
    if (input_is_terminal() && output_is_terminal()) {
        options.open_file = calc::cli::open_with_system;
    }
    if (!editing) return calc::cli::run_repl(std::cin, std::cout, session, options);

    // Up brings back the restored calculations, newest first.
    std::vector<std::string> history;
    for (const calc::session::Entry& entry : session.history()) history.push_back(entry.input);
    calc::cli::TerminalLines lines(std::cout, std::move(history));
    return calc::cli::run_repl(lines, std::cout, session, options);
}
