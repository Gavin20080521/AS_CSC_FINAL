#include "repl.hpp"

#include <algorithm>
#include <format>
#include <istream>
#include <ostream>

#include "calc/expr/limits.hpp"
#include "calc/expr/number.hpp"
#include "session_path.hpp"

namespace calc::cli {
namespace {

constexpr std::string_view kBanner =
    "Calculator (first runnable loop). Type an expression such as (1+2)*3, or :help.\n";

constexpr std::string_view kHelp =
    "Type an expression and press Enter, for example (1+2)*3 or 2*sqrt(2).\n"
    "  Numbers:    12  1.5  .5  2.5e-3   (an e right after a number always starts an "
    "exponent)\n"
    "  Operators:  + - * / ^ and parentheses. ^ is done first and from the right, so\n"
    "              2^3^2 is 2^(3^2) and -2^2 is -(2^2); then * and /; then + and -.\n"
    "  Functions:  sqrt(x)  cbrt(x)  root(x, n)  abs(x)  exp(x)  ln(x)  log(x)\n"
    "              root(x, n) is the n-th root of x; ln is to base e, log to base 10.\n"
    "  Constants:  pi  e\n"
    "  Names are case-sensitive: pi, not PI. Write every multiplication with *, for\n"
    "  example 2*(3+4) and 2*pi.\n"
    "Successful calculations are saved, and restored when the program starts again.\n"
    "Only one calc program at a time can save to a session file; others only calculate.\n"
    "Commands:\n"
    "  :history  list the calculations, oldest first\n"
    "  :help     show this help\n"
    "  :quit     exit (:q and the end of the input, Ctrl-D, also exit)\n"
    "Only when the session file cannot be used (a warning at the start says so):\n"
    "  :recover  keep its good calculations and this run's, and start saving again\n"
    "  :reset    keep only this run's calculations, and start saving again\n"
    "Keys in a terminal:\n"
    "  Left, Right          move the cursor\n"
    "  Home, End            go to the start or the end of the line (also Ctrl-A, Ctrl-E)\n"
    "  Backspace, Delete    delete the character before or under the cursor\n"
    "  Up, Down             go through earlier lines: the restored calculations, then\n"
    "                       every line typed in this run, errors too\n"
    "  Ctrl-C               drop the line;  Ctrl-D on an empty line: exit\n";

// The lines of a stream, such as a file or a pipe.
class StreamLines : public LineSource {
  public:
    explicit StreamLines(std::istream& in) : in_(in) {}
    std::optional<InputLine> next_line() override { return read_line(in_, expr::kMaxInputLength); }

  private:
    std::istream& in_;
};

std::string_view trim(std::string_view text) {
    const auto is_space = [](char c) { return c == ' ' || c == '\t'; };
    while (!text.empty() && is_space(text.front())) text.remove_prefix(1);
    while (!text.empty() && is_space(text.back())) text.remove_suffix(1);
    return text;
}

// "1 calculation", "2 calculations"
std::string calculations(std::size_t count) {
    return std::format("{} calculation{}", count, count == 1 ? "" : "s");
}

void print_error(std::ostream& out, std::string_view input, const expr::Error& error) {
    out << "Error: " << error.message << '\n' << error_marker(input, error.span);
}

// Printed once at the start: whether this program can save, and what was in the file.
// `home` is the user's home folder, which the messages write as ~ (Options::home).
void print_session_status(std::ostream& out, const session::Session& session,
                          std::string_view home) {
    const std::string file = display_path(session.path(), home);
    if (session.not_a_file()) {
        out << std::format(
            "Warning: '{}' is {}, not a regular file, so it cannot be the session file.\n"
            "This program can calculate, but it will not save anything. To save, start calc "
            "again with --session and a file name.\n",
            file, *session.not_a_file());
        return;  // nothing was read from it, and it will not be changed
    }
    if (session.read_only()) {
        const session::FileLock::Problem& problem = *session.lock_problem();
        if (problem.failure == session::FileLock::Failure::InUse) {
            out << std::format(
                "Warning: another calc program is using the session file '{}'.\n"
                "This one can calculate, but it will not save anything. To save, quit the "
                "other one, then start calc again.\n",
                file);
        } else {
            out << std::format(
                "Warning: cannot get write access to the session file '{}' ({}).\n"
                "This program can calculate, but it will not save anything.\n",
                file, problem.message);
        }
    }
    if (session.damaged() && session.read_only()) {
        out << std::format("The session file '{}' cannot be used ({}).\n", file, session.problem());
    } else if (session.damaged()) {
        out << std::format(
            "Warning: the session file '{}' cannot be used ({}).\n"
            "It has not been changed, and this run's calculations will not be saved until you "
            "type:\n"
            "  :recover  to keep the {} from the file that passed the checks, plus this run's\n"
            "  :reset    to keep only this run's calculations\n"
            "Both first rename the file to '{}.damaged-N' (the first unused N), so it is kept.\n",
            file, session.problem(), calculations(session.recoverable_count()), file);
    } else if (session.restored_count() > 0) {
        out << std::format("Restored {} from '{}' (:history lists them).\n",
                           calculations(session.restored_count()), file);
    } else if (!session.read_only()) {
        out << std::format("Calculations will be saved in '{}'.\n", file);
    }
}

// Printed at the end if some of this run's calculations are not in the file.
void print_unsaved(std::ostream& out, const session::Session& session, std::string_view home) {
    if (session.unsaved_count() == 0) return;
    const std::string count = calculations(session.unsaved_count());
    const std::string file = display_path(session.path(), home);
    if (session.not_a_file()) {
        out << std::format("Not saved: {} from this run, because '{}' is {}, not a regular file.\n",
                           count, file, *session.not_a_file());
    } else if (session.read_only()) {
        const bool in_use = session.lock_problem()->failure == session::FileLock::Failure::InUse;
        out << std::format(
            "Not saved: {} from this run, because {} '{}'.\n", count,
            in_use ? "another calc program is using" : "this program has no write access to", file);
    } else if (session.damaged()) {
        out << std::format(
            "Not saved: {} from this run, because '{}' cannot be used. That file was not "
            "changed.\n",
            count, file);
    } else {
        out << std::format("Not saved: {} from this run, because saving to '{}' failed.\n", count,
                           file);
    }
}

void print_history(std::ostream& out, const session::Session& session) {
    if (session.history().empty()) {
        out << "No calculations yet.\n";
        return;
    }
    std::size_t number = 0;
    for (const session::Entry& entry : session.history()) {
        out << std::format("{:>3}. {} = {}\n", ++number, entry.input,
                           expr::format_for_display(entry.value));
    }
}

// :recover and :reset
void recover_or_reset(std::ostream& out, session::Session& session, std::string_view command,
                      std::string_view home) {
    if (session.not_a_file()) {
        out << std::format(
            "Error: {} cannot be used: '{}' is {}, not a regular file. Nothing was renamed or "
            "saved.\n",
            command, display_path(session.path(), home), *session.not_a_file());
        return;
    }
    if (session.read_only()) {
        out << std::format(
            "Error: {} cannot be used: this program cannot write the session file (see the "
            "warning at the start).\n",
            command);
        return;
    }
    if (!session.damaged()) {
        out << std::format(
            "Error: The session file is fine. {} is only for a file that cannot be used.\n",
            command);
        return;
    }
    const auto backup = command == ":recover" ? session.recover() : session.reset();
    if (!backup) {
        out << std::format("Error: {} did not work: {}.\n", command, backup.error());
        return;
    }
    out << std::format("The damaged file is now '{}'.\nSaved {} in '{}'; saving is on again.\n",
                       display_path(*backup, home), calculations(session.history().size()),
                       display_path(session.path(), home));
}

// Returns false when the loop should stop.
bool run_command(std::ostream& out, session::Session& session, std::string_view command,
                 std::string_view home) {
    if (command == ":quit" || command == ":q") return false;
    if (command == ":help") {
        out << kHelp;
    } else if (command == ":history") {
        print_history(out, session);
    } else if (command == ":recover" || command == ":reset") {
        recover_or_reset(out, session, command, home);
    } else {
        out << std::format("Error: Unknown command '{}'. Type :help to see the commands.\n",
                           command);
    }
    return true;
}

}  // namespace

std::optional<InputLine> read_line(std::istream& in, std::size_t limit) {
    InputLine line;
    bool read_anything = false;
    char last = '\0';
    char c = '\0';
    while (in.get(c)) {
        read_anything = true;
        if (c == '\n') break;
        if (line.text.size() < limit) line.text.push_back(c);
        ++line.length;
        last = c;
    }
    if (!read_anything) return std::nullopt;  // end of the input
    if (last == '\r') {
        --line.length;
        if (line.text.size() > line.length) line.text.pop_back();
    }
    return line;
}

std::string error_marker(std::string_view input, expr::Span span) {
    const std::size_t begin = std::min(span.begin, input.size());
    const std::size_t end = std::clamp(span.end, begin, input.size());
    std::string marks = "  ";
    for (std::size_t i = 0; i < begin; ++i) marks += input[i] == '\t' ? '\t' : ' ';
    // One mark per character: UTF-8 continuation bytes (binary 10xxxxxx) are not counted.
    std::size_t width = 0;
    for (std::size_t i = begin; i < end; ++i) {
        if ((static_cast<unsigned char>(input[i]) & 0xC0) != 0x80) ++width;
    }
    marks.append(std::max<std::size_t>(width, 1), '^');
    return std::format("  {}\n{}\n", input, marks);
}

int run_repl(std::istream& in, std::ostream& out, session::Session& session,
             const Options& options) {
    StreamLines lines(in);
    return run_repl(lines, out, session, options);
}

int run_repl(LineSource& lines, std::ostream& out, session::Session& session,
             const Options& options) {
    out << kBanner;
    print_session_status(out, session, options.home);
    bool at_end_of_input = false;
    while (true) {
        if (options.show_prompt) out << "> " << std::flush;
        const std::optional<InputLine> line = lines.next_line();
        if (!line) {
            at_end_of_input = true;
            break;
        }
        if (options.echo_input) out << "> " << line->text << '\n';
        // Check the length first: a line over the limit was not stored completely.
        if (line->length > expr::kMaxInputLength) {
            out << std::format("Error: Input is too long: {} characters (the limit is {})\n",
                               line->length, expr::kMaxInputLength);
            continue;
        }
        const std::string_view text = trim(line->text);
        if (text.empty()) continue;
        if (text.front() == ':') {
            if (!run_command(out, session, text, options.home)) break;
            continue;
        }
        // Evaluates, adds a success to the history and saves it; errors change nothing.
        const session::Calculation calculation = session.calculate(text);
        if (!calculation.value) {
            print_error(out, text, calculation.value.error());  // then keep reading
            continue;
        }
        out << "= " << expr::format_for_display(*calculation.value) << '\n';
        if (calculation.save_error) {
            out << std::format("Warning: not saved: {}.\n", *calculation.save_error);
        }
    }
    // After Ctrl-D in a terminal, end the prompt line so the shell starts on a new line.
    // (With line editing, TerminalLines has done that.)
    if (at_end_of_input && options.show_prompt) out << '\n';
    print_unsaved(out, session, options.home);
    return 0;
}

}  // namespace calc::cli
