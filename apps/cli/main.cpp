#include <cstddef>
#include <filesystem>
#include <iostream>
#include <span>
#include <string_view>

#if defined(_WIN32)
#include <io.h>
#else
#include <unistd.h>
#endif

#include "repl.hpp"

namespace {

constexpr std::string_view kUsage =
    "Usage: calc [--session FILE] [--echo] [--help]\n"
    "Reads arithmetic expressions, one per line, and prints their values.\n"
    "Successful calculations are saved in FILE and restored the next time the program\n"
    "starts. The default FILE is calc-session.txt in the current directory.\n"
    "With --echo, input from a file or a pipe is printed after a \"> \" prompt, line by\n"
    "line, so that the output reads like the same input typed in a terminal.\n";

bool input_is_terminal() {
#if defined(_WIN32)
    return _isatty(0) != 0;
#else
    return isatty(STDIN_FILENO) != 0;
#endif
}

}  // namespace

int main(int argc, char* argv[]) {
    const std::span<char*> args(argv, static_cast<std::size_t>(argc));
    std::filesystem::path session_file = "calc-session.txt";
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

    // Reads the session file, if there is one. Nothing is written until a calculation.
    calc::session::Session session = calc::session::Session::open(session_file);
    calc::cli::Options options;
    // Show the "> " prompt only when a person is typing, not when input comes from a file.
    options.show_prompt = input_is_terminal();
    // In a terminal, the terminal itself shows what is typed, so --echo has nothing to add.
    options.echo_input = echo && !options.show_prompt;
    return calc::cli::run_repl(std::cin, std::cout, session, options);
}
