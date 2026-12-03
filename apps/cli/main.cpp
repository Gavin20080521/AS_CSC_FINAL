#include <cstddef>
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
    "Usage: calc [--help]\n"
    "Reads arithmetic expressions, one per line, and prints their values.\n";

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
    for (std::size_t i = 1; i < args.size(); ++i) {
        const std::string_view arg = args[i];
        if (arg == "--help" || arg == "-h") {
            std::cout << kUsage;
            return 0;
        }
        std::cerr << "calc: unknown option '" << arg << "'\n" << kUsage;
        return 2;
    }

    calc::cli::Options options;
    // Show the "> " prompt only when a person is typing, not when input comes from a file.
    options.show_prompt = input_is_terminal();
    return calc::cli::run_repl(std::cin, std::cout, options);
}
