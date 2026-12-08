// Runs one transcript test. A transcript is a text file that shows commands and what a
// terminal prints for them, as if someone had typed them (docs/tests.md describes the
// format). This program runs the commands and checks that they print exactly that.
//
// Usage: transcript_test <calc program> <transcript file> <scratch folder>
//
// The scratch folder is deleted and created again. The commands run one after another in
// its empty subfolder "work", which is also HOME, so a test never reads or changes your own
// files. What the commands printed is kept in <scratch folder>/actual.txt.
//
// With the environment variable CALC_UPDATE_TRANSCRIPTS=1, a transcript whose output has
// changed is rewritten with the new output instead of failing. Check the change with
// `git diff` before committing it.
//
// POSIX only: the commands run in /bin/sh.

#include <sys/wait.h>

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <iostream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "test_files.hpp"

namespace fs = std::filesystem;
using calc::testing::read_file;
using calc::testing::write_file;

namespace {

struct Command {
    std::string text;                // the command line, without "$ "
    std::vector<std::string> input;  // the lines typed into calc: the "> " lines after it
};

struct Paths {
    fs::path calc;    // the calc program
    fs::path work;    // where the commands run; also HOME
    fs::path input;   // what is typed into a command
    fs::path output;  // what a command printed
};

// Splits text into lines, without their line breaks. Spaces, tabs and '\r' at the end of a
// line are removed, so they never make a difference (and Git's whitespace check, which
// rejects them, stays happy with transcripts).
std::vector<std::string> split_lines(std::string_view text) {
    std::vector<std::string> lines;
    while (!text.empty()) {
        const std::size_t end = text.find('\n');
        std::string_view line = text.substr(0, end);
        while (!line.empty() &&
               (line.back() == ' ' || line.back() == '\t' || line.back() == '\r')) {
            line.remove_suffix(1);
        }
        lines.emplace_back(line);
        if (end == std::string_view::npos) break;
        text.remove_prefix(end + 1);
    }
    return lines;
}

std::string join_lines(const std::vector<std::string>& lines) {
    std::string text;
    for (const std::string& line : lines) text += line + '\n';
    return text;
}

// "$ calc ..." runs calc, and the "> " lines after it are typed into it. So does
// "$ cd FOLDER && calc ...", which runs calc in another folder. Returns where "calc" starts
// in the command, or std::string_view::npos for a command that does not run calc this way.
std::size_t calc_position(std::string_view command) {
    std::size_t start = 0;
    if (command.starts_with("cd ")) {
        const std::size_t and_and = command.find(" && ");
        if (and_and == std::string_view::npos) return std::string_view::npos;
        start = and_and + 4;
    }
    const std::string_view rest = command.substr(start);
    return rest == "calc" || rest.starts_with("calc ") ? start : std::string_view::npos;
}

bool runs_calc(std::string_view command) {
    return calc_position(command) != std::string_view::npos;
}

// Quotes text for /bin/sh.
std::string quote(std::string_view text) {
    std::string quoted = "'";
    for (const char c : text) {
        if (c == '\'') {
            quoted += "'\\''";
        } else {
            quoted += c;
        }
    }
    return quoted + "'";
}

// Finds the commands and the lines typed into calc. The "#" lines before the first command
// go to `header`. Every other line is what the commands are expected to print; it is checked
// by comparing the whole transcript. Returns an error message, or an empty string.
std::string parse(const std::vector<std::string>& lines, std::vector<std::string>& header,
                  std::vector<Command>& commands) {
    for (std::size_t i = 0; i < lines.size(); ++i) {
        const std::string& line = lines[i];
        if (line.starts_with("$ ")) {
            commands.push_back({line.substr(2), {}});
        } else if (commands.empty()) {
            if (!line.empty() && !line.starts_with('#')) {
                return std::format("line {}: only # comments can come before the first command",
                                   i + 1);
            }
            header.push_back(line);
        } else if (runs_calc(commands.back().text) && (line == ">" || line.starts_with("> "))) {
            commands.back().input.push_back(line.size() > 2 ? line.substr(2) : "");
        }
    }
    if (commands.empty()) return "no command (a line that starts with \"$ \")";
    return {};
}

// Runs one command in /bin/sh and returns the lines it printed (standard output and standard
// error together, as a terminal shows them), then "[exit status N]" if it did not exit with 0.
std::vector<std::string> run(const Command& command, const Paths& paths) {
    write_file(paths.input, join_lines(command.input));
    std::string text = command.text;
    // calc prints each typed line itself, at the moment it reads it (--echo).
    if (const std::size_t at = calc_position(text); at != std::string_view::npos) {
        text = text.substr(0, at) + quote(paths.calc.string()) + " --echo" + text.substr(at + 4);
    }
    const std::string script = std::format(
        "export PATH={}:\"$PATH\" HOME={} LC_ALL=C\n"
        "unset XDG_DATA_HOME\n"
        "cd {} || exit 125\n"
        "{{\n{}\n}} <{} >{} 2>&1\n",
        quote(paths.calc.parent_path().string()), quote(paths.work.string()),
        quote(paths.work.string()), text, quote(paths.input.string()),
        quote(paths.output.string()));
    int status = std::system(script.c_str());
    int exit_status = -1;
    if (status != -1 && WIFEXITED(status)) {
        exit_status = WEXITSTATUS(status);
    } else if (status != -1 && WIFSIGNALED(status)) {
        exit_status = 128 + WTERMSIG(status);
    }
    std::vector<std::string> lines = split_lines(read_file(paths.output));
    if (exit_status != 0) lines.push_back(std::format("[exit status {}]", exit_status));
    return lines;
}

// Prints both versions, line by line: "  " marks a line in both, "- " a line only in the
// transcript, "+ " a line only in what the commands printed. The lines in both are a longest
// common subsequence, so a changed line shows up as one "-" and one "+".
void print_diff(const std::vector<std::string>& expected, const std::vector<std::string>& actual) {
    const std::size_t n = expected.size();
    const std::size_t m = actual.size();
    // common[i][j]: the length of the longest common subsequence of expected[i..], actual[j..]
    std::vector<std::vector<std::size_t>> common(n + 1, std::vector<std::size_t>(m + 1, 0));
    for (std::size_t i = n; i-- > 0;) {
        for (std::size_t j = m; j-- > 0;) {
            common[i][j] = expected[i] == actual[j] ? common[i + 1][j + 1] + 1
                                                    : std::max(common[i + 1][j], common[i][j + 1]);
        }
    }
    std::size_t i = 0;
    std::size_t j = 0;
    while (i < n || j < m) {
        if (i < n && j < m && expected[i] == actual[j]) {
            std::cout << "  " << expected[i] << '\n';
            ++i;
            ++j;
        } else if (i < n && (j == m || common[i + 1][j] >= common[i][j + 1])) {
            std::cout << "- " << expected[i] << '\n';
            ++i;
        } else {
            std::cout << "+ " << actual[j] << '\n';
            ++j;
        }
    }
}

}  // namespace

int main(int argc, char* argv[]) {
    if (argc != 4) {
        std::cerr << "Usage: transcript_test <calc program> <transcript file> <scratch folder>\n";
        return 2;
    }
    const fs::path transcript = fs::absolute(argv[2]);
    const fs::path scratch = fs::absolute(argv[3]);
    const Paths paths{fs::absolute(argv[1]), scratch / "work", scratch / "input.txt",
                      scratch / "output.txt"};
    if (!fs::is_regular_file(transcript)) {
        std::cerr << "Cannot read the transcript " << transcript.string() << '\n';
        return 2;
    }
    fs::remove_all(scratch);
    fs::create_directories(paths.work);

    const std::vector<std::string> expected = split_lines(read_file(transcript));
    std::vector<std::string> actual;  // starts with the "#" lines; then each command's
    std::vector<Command> commands;
    if (const std::string error = parse(expected, actual, commands); !error.empty()) {
        std::cerr << transcript.string() << ": " << error << '\n';
        return 2;
    }
    for (const Command& command : commands) {
        actual.push_back("$ " + command.text);
        for (std::string& line : run(command, paths)) actual.push_back(std::move(line));
    }
    const fs::path actual_file = scratch / "actual.txt";
    write_file(actual_file, join_lines(actual));
    if (actual == expected) {
        std::cout << "ok: " << transcript.string() << '\n';
        return 0;
    }

    const char* update = std::getenv("CALC_UPDATE_TRANSCRIPTS");
    if (update != nullptr && std::string_view(update) == "1") {
        write_file(transcript, join_lines(actual));
        std::cout << "Updated " << transcript.string() << ". Check the change with git diff.\n";
        return 0;
    }
    std::cout << "FAILED: " << transcript.string() << '\n'
              << "The commands did not print what the transcript shows. A line marked - is only\n"
              << "in the transcript, a line marked + only in what the commands printed:\n\n";
    print_diff(expected, actual);
    std::cout << "\nWhat the commands printed is in " << actual_file.string() << ".\n"
              << "If that is the new, intended behavior, update the transcripts with\n"
              << "  CALC_UPDATE_TRANSCRIPTS=1 ctest --preset debug -R transcript\n"
              << "and check the change with git diff.\n";
    return 1;
}
