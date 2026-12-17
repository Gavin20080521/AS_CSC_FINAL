#include "repl.hpp"

#include <algorithm>
#include <cstddef>
#include <format>
#include <istream>
#include <optional>
#include <ostream>
#include <string>
#include <utility>
#include <vector>

#include "calc/expr/display.hpp"
#include "calc/expr/fraction.hpp"
#include "calc/expr/functions.hpp"
#include "calc/expr/limits.hpp"
#include "calc/expr/parentheses.hpp"
#include "calc/expr/trig.hpp"
#include "calc/expr/utf8.hpp"
#include "graph_command.hpp"
#include "graph_page.hpp"
#include "line_editor.hpp"
#include "session_path.hpp"
#include "table_command.hpp"

namespace calc::cli {
namespace {

constexpr std::string_view kBanner = "Calculator. Type an expression such as (1+2)*3, or :help.\n";

constexpr std::string_view kHelp =
    "Type an expression and press Enter, for example (1+2)*3 or 2*sqrt(2).\n"
    "  Numbers:    12  1.5  .5  2.5e-3. An e right after a number always starts an\n"
    "              exponent: 2e3 is 2000.\n"
    "  Operators:  + - * / ^ and parentheses. ^ is done first and from the right, so\n"
    "              2^3^2 is 2^(3^2) and -2^2 is -(2^2); then * and /; then + and -.\n"
    "              Each ) missing at the end of a line is added, as on a TI-84:\n"
    "              2*(3+4 is 2*(3+4). So is each one missing before -> or >Frac.\n"
    "              The * can be left out, as in 2pi, 2(3+4), (1+2)(3+4), (1+2)3 and\n"
    "              AB, but not before a number after a number or a name: 2 3 and A2\n"
    "              are errors. It is done like a written *, so 1/2pi is (1/2)*pi, as\n"
    "              on a TI-84: write 1/(2pi) for 1/(2*pi). 2e is not 2 times e (see\n"
    "              Numbers): write 2*e.\n"
    "  Functions:  sqrt(x)  cbrt(x)  root(x, n)  abs(x)  exp(x)  ln(x)  log(x)\n"
    "              sin(x)  cos(x)  tan(x)  asin(x)  acos(x)  atan(x)\n"
    "              root(x, n) is the n-th root of x; ln is to base e, log to base 10.\n"
    "              Angles are in radians or in degrees: see :mode below.\n"
    "  Constants:  pi  e\n"
    "  Variables:  5->A stores 5 in A, and 1+2->A stores 3: -> and the variable end\n"
    "              the line, unless >Frac follows (see Fractions).\n"
    "              Then A can be used like a number, as in A^2; :vars lists them.\n"
    "              A variable is one letter, A to Z or a to z, except e. A and a are\n"
    "              two variables.\n"
    "  Y1 to Y0:   ten functions of x that you define, as on the Y= screen of a\n"
    "              TI-84: Y1 to Y9 and Y0. Y1=x^2-2 defines Y1; then Y1(3) is 7.\n"
    "              Y1= deletes it, and :funcs lists them all. One function can use\n"
    "              another: in Y2=2Y1, Y1 means Y1(x). y1 is Y1, and X is x. Any\n"
    "              other letter is a variable, with its value when Y1 is used.\n"
    "  Fractions:  0.75>Frac shows 3/4: >Frac at the end of a line shows the result\n"
    "              as a fraction, and 1/3->A>Frac stores 1/3 in A and shows 1/3.\n"
    "              Ans and the variables keep the number itself. With no fraction\n"
    "              close enough (a numerator of up to 6 digits, a denominator of up\n"
    "              to 4), the number is shown as usual, as for pi>Frac.\n"
    "  Ans:        the last result, or 0 if there is none yet.\n"
    "              A line that starts with + * / ^ -> or > (or × ÷ → ►) goes on\n"
    "              from it: *2 is Ans*2, ->A stores the last result in A,\n"
    "              and >Frac shows it as a fraction. In a terminal, Ans appears\n"
    "              as soon as the operator is typed. -2 is still minus 2.\n"
    "  Symbols:    π √( × ÷ − → ►Frac can be typed or pasted instead of\n"
    "              pi sqrt( * / - -> >Frac, as in 2π, √(16), 9÷3 and 5→A. On a Mac,\n"
    "              Option-P types π, Option-V √ and Option-/ ÷.\n"
    "  Names are case-sensitive: pi, not PI.\n"
    "Successful calculations, the variables and the functions are saved, and restored\n"
    "when the program starts again.\n"
    "Only one calc program at a time can save to a session file; any other one only\n"
    "calculates.\n"
    "Commands:\n"
    "  :history  list the calculations, oldest first\n"
    "  :vars     list the variables and their values\n"
    "  :funcs    list the functions Y1 to Y9 and Y0\n"
    "  :table    show their values for many x, like TABLE on a TI-84, as in :table Y1\n"
    "            Y2 from -2 to 2 step 0.5. Any part can be left out: :table alone has\n"
    "            all functions, and x = 0, 1, 2 and so on to 10.\n"
    "  :graph    draw functions and show them in the browser, as in :graph Y1 Y2;\n"
    "            :graph alone draws all. :graph Y1 as my.svg also saves the picture.\n"
    "  :window   show or change what graphs show, as in :window -5 5 -3 3: x from -5\n"
    "            to 5 and y from -3 to 3. :window standard is -10 to 10. It is saved.\n"
    "  :open     open the page with the last graph again\n"
    "  :mode     show the modes and how to change them: the angle unit (rad, deg),\n"
    "            how results are written (normal, sci, eng) and their decimals\n"
    "            (float, fix 0 to fix 9), as in :mode sci. Changes are saved.\n"
    "  :help     show this help\n"
    "  :quit     exit (:q and the end of the input, Ctrl-D, also exit)\n"
    "Only when the session file cannot be used (a warning at the start says so):\n"
    "  :recover  keep its good calculations and this run's, and start saving again\n"
    "  :reset    keep only this run's calculations, and start saving again\n"
    "Keys in a terminal:\n"
    "  Left, Right          move the cursor\n"
    "  Home, End            go to the start or end of the line (also Ctrl-A, Ctrl-E)\n"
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

// "a", "a and b", "a, b and c"
std::string join_with_and(const std::vector<std::string>& parts) {
    std::string text;
    for (std::size_t i = 0; i < parts.size(); ++i) {
        if (i > 0) text += i + 1 == parts.size() ? " and " : ", ";
        text += parts[i];
    }
    return text;
}

// "1 calculation", "2 calculations"
std::string counted(std::size_t count, std::string_view thing) {
    return std::format("{} {}{}", count, thing, count == 1 ? "" : "s");
}

// How much there is of what a session file holds.
struct Contents {
    std::size_t calculations = 0;
    std::size_t variables = 0;
    std::size_t functions = 0;
};

// "3 calculations, 2 variables and 1 function". Leaves out what there is none of, unless
// there is nothing at all: "0 calculations".
std::string contents_text(const Contents& contents) {
    std::vector<std::string> parts;
    if (contents.calculations > 0) parts.push_back(counted(contents.calculations, "calculation"));
    if (contents.variables > 0) parts.push_back(counted(contents.variables, "variable"));
    if (contents.functions > 0) parts.push_back(counted(contents.functions, "function"));
    if (parts.empty()) return counted(0, "calculation");
    return join_with_and(parts);
}

// The commands that list it: ":history lists them", ":history and :vars list them".
std::string commands_that_list(const Contents& contents) {
    std::vector<std::string> commands;
    if (contents.calculations > 0) commands.emplace_back(":history");
    if (contents.variables > 0) commands.emplace_back(":vars");
    if (contents.functions > 0) commands.emplace_back(":funcs");
    return join_with_and(commands) + (commands.size() == 1 ? " lists them" : " list them");
}

// "RAD", "DEG": the angle mode as a TI-84 shows it in its status bar, shortened.
std::string_view angle_mode_short_name(expr::AngleMode mode) {
    return mode == expr::AngleMode::Degrees ? "DEG" : "RAD";
}

// "RAD (radians)", "DEG (degrees)"
std::string angle_mode_name(expr::AngleMode mode) {
    return std::format("{} ({})", angle_mode_short_name(mode),
                       mode == expr::AngleMode::Degrees ? "degrees" : "radians");
}

// "NORMAL FLOAT", "SCI FIX 2": the display mode in the words of the TI-84 MODE screen.
std::string display_mode_name(expr::DisplayMode mode) {
    std::string_view notation = "NORMAL";
    if (mode.notation == expr::Notation::Scientific) notation = "SCI";
    if (mode.notation == expr::Notation::Engineering) notation = "ENG";
    if (!mode.fix) return std::format("{} FLOAT", notation);
    return std::format("{} FIX {}", notation, *mode.fix);
}

// "Display mode: SCI FIX 2 (12345.678 is shown as 1.23e4).": the same number every time, so
// that the line shows what the mode does.
std::string display_mode_line(expr::DisplayMode mode) {
    return std::format("Display mode: {} (12345.678 is shown as {}).\n", display_mode_name(mode),
                       expr::format_for_display(12345.678, mode));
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
            file, session.problem(),
            contents_text({session.recoverable_count(), session.recoverable_variable_count(),
                           session.recoverable_function_count()}),
            file);
    } else if (session.restored_count() > 0 || !session.variables().empty() ||
               !session.functions().empty()) {
        const Contents restored{session.restored_count(), session.variables().size(),
                                session.functions().size()};
        out << std::format("Restored {} from '{}' ({}).\n", contents_text(restored), file,
                           commands_that_list(restored));
    } else if (!session.read_only()) {
        out << std::format("Calculations will be saved in '{}'.\n", file);
    }
    // The defaults, radians and NORMAL FLOAT, are not mentioned.
    if (session.angle_mode() == expr::AngleMode::Degrees) {
        out << std::format("Angle mode: {}.\n", angle_mode_name(session.angle_mode()));
    }
    if (session.display_mode() != expr::DisplayMode{}) {
        out << display_mode_line(session.display_mode());
    }
}

// Printed at the end if some of this run's calculations, its functions, its modes or its window
// are not in the file.
void print_unsaved(std::ostream& out, const session::Session& session, std::string_view home) {
    std::vector<std::string> parts;  // what is not saved, such as "the angle mode (DEG)"
    if (session.unsaved_count() > 0) {
        parts.push_back(counted(session.unsaved_count(), "calculation"));
    }
    for (const char digit : session.unsaved_functions()) {
        const bool deleted = !session.functions().contains(digit);
        parts.push_back(std::format("{} {}", deleted ? "the deletion of" : "the function",
                                    expr::function_name(digit)));
    }
    if (session.angle_mode_unsaved()) {
        parts.push_back(
            std::format("the angle mode ({})", angle_mode_short_name(session.angle_mode())));
    }
    if (session.display_mode_unsaved()) {
        parts.push_back(
            std::format("the display mode ({})", display_mode_name(session.display_mode())));
    }
    if (session.window_unsaved()) parts.emplace_back("the window");
    if (parts.empty()) return;
    const std::string count = join_with_and(parts);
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

// How a result is shown: as a fraction if its line ends with >Frac (step 11), and otherwise
// in the display mode.
std::string result_text(double value, bool as_fraction, const session::Session& session) {
    return as_fraction ? expr::format_as_fraction(value, session.display_mode())
                       : expr::format_for_display(value, session.display_mode());
}

// :vars lists the variables that have a value (R11), A to Z, then a to z. Always as numbers:
// >Frac changes only how the result of its own line is shown.
void print_variables(std::ostream& out, const session::Session& session) {
    if (session.variables().empty()) {
        out << "No variables yet. Store a value with ->, as in 5->A.\n";
        return;
    }
    for (const auto& [name, value] : session.variables()) {
        out << std::format("{} = {}\n", name,
                           expr::format_for_display(value, session.display_mode()));
    }
}

// :funcs lists the functions that are defined (R12), Y1 to Y9, then Y0.
void print_functions(std::ostream& out, const session::Session& session) {
    if (session.functions().empty()) {
        out << kNoFunctions;
        return;
    }
    for (const auto& [digit, function] : session.functions()) {
        out << expr::definition_text(digit, function) << '\n';
    }
}

void print_history(std::ostream& out, const session::Session& session) {
    if (session.history().empty()) {
        out << "No calculations yet.\n";
        return;
    }
    std::size_t number = 0;
    for (const session::Entry& entry : session.history()) {
        const bool as_fraction = expr::ends_with_to_fraction(entry.input);
        out << std::format("{:>3}. {} = {}\n", ++number, entry.input,
                           result_text(entry.value, as_fraction, session));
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
                       display_path(*backup, home),
                       contents_text({session.history().size(), session.variables().size(),
                                      session.functions().size()}),
                       display_path(session.path(), home));
}

// :mode with nothing after it: the modes, and how to change them.
void print_modes(std::ostream& out, const session::Session& session) {
    const bool degrees = session.angle_mode() == expr::AngleMode::Degrees;
    out << std::format("Angle mode: {}. Type :mode {} for {}.\n",
                       angle_mode_name(session.angle_mode()), degrees ? "rad" : "deg",
                       degrees ? "radians" : "degrees")
        << display_mode_line(session.display_mode())
        << "  Type :mode normal, :mode sci or :mode eng for the notation,\n"
           "  and :mode float or :mode fix 0 to :mode fix 9 for the decimals.\n";
}

// The display mode after ":mode <argument>", which changes one part of `mode`: normal, sci
// or eng, the notation; float, or fix, spaces and a digit, the decimals. Nothing if
// `argument` is not one of these.
std::optional<expr::DisplayMode> changed_display_mode(expr::DisplayMode mode,
                                                      std::string_view argument) {
    if (argument == "normal") {
        mode.notation = expr::Notation::Normal;
    } else if (argument == "sci") {
        mode.notation = expr::Notation::Scientific;
    } else if (argument == "eng") {
        mode.notation = expr::Notation::Engineering;
    } else if (argument == "float") {
        mode.fix.reset();
    } else if (argument.size() > 3 && argument.starts_with("fix") &&
               (argument[3] == ' ' || argument[3] == '\t')) {
        const std::string_view digits = trim(argument.substr(3));
        if (digits.size() != 1 || digits[0] < '0' || digits[0] - '0' > expr::kMaxFix) {
            return std::nullopt;
        }
        mode.fix = digits[0] - '0';
    } else {
        return std::nullopt;
    }
    return mode;
}

// :mode shows the modes; :mode and the name of a mode changes one of them. A change is saved
// at once if this program saves (docs/01-requirements.md, section 3.7).
void mode_command(std::ostream& out, session::Session& session, std::string_view argument) {
    if (argument.empty()) {
        print_modes(out, session);
        return;
    }
    std::optional<std::string> save_error;
    if (argument == "rad" || argument == "deg") {
        const expr::AngleMode mode =
            argument == "deg" ? expr::AngleMode::Degrees : expr::AngleMode::Radians;
        save_error = session.set_angle_mode(mode);
        out << std::format("Angle mode: {}.\n", angle_mode_name(mode));
    } else if (const std::optional<expr::DisplayMode> mode =
                   changed_display_mode(session.display_mode(), argument)) {
        save_error = session.set_display_mode(*mode);
        out << display_mode_line(*mode);
    } else if (argument.starts_with("fix")) {  // such as "fix", "fix 10" or "fix2"
        out << "Error: Type :mode fix and the number of decimals, 0 to 9, as in :mode fix 2.\n";
        return;
    } else {
        out << std::format("Error: Unknown mode '{}'. Type :mode to see the modes.\n", argument);
        return;
    }
    if (save_error) out << std::format("Warning: not saved: {}.\n", *save_error);
}

// A line such as "Y1=x^2-2", which defines a function, or "Y1=", which deletes it (S10). Neither
// is a calculation: Ans and the history stay the same. `definition` is what find_definition()
// found in `line`.
void define_or_delete(std::ostream& out, session::Session& session, std::string_view line,
                      const expr::DefinitionLine& definition) {
    const char digit = definition.digit;
    std::optional<std::string> save_error;
    if (definition.text.empty()) {
        const auto found = session.functions().find(digit);
        if (found == session.functions().end()) {
            out << std::format("Error: {} is not defined, so there is nothing to delete.\n",
                               expr::function_name(digit));
            return;
        }
        out << std::format("Deleted: {}\n", expr::definition_text(digit, found->second));
        save_error = session.delete_function(digit);
    } else {
        // The ')' missing at the end are added, as in a line to calculate (S4).
        const std::string text = expr::close_parentheses(definition.text);
        expr::Result<expr::Function> function = expr::make_function(text);
        if (!function) {  // a function that was defined before stays as it was
            expr::Error error = function.error();
            error.span.begin += definition.text_begin;
            error.span.end += definition.text_begin;
            const std::string input = std::string(line.substr(0, definition.text_begin)) + text;
            print_error(out, input, error, session);
            return;
        }
        out << expr::definition_text(digit, *function) << '\n';
        save_error = session.set_function(digit, std::move(*function));
        // They can be defined later, but a name may also be a typing mistake, as in sn(x).
        const std::vector<std::string> undefined = expr::undefined_names(
            *session.functions().at(digit).body, session.variables(), session.functions());
        if (!undefined.empty()) {
            out << std::format("Note: {} {} not defined yet.\n", join_with_and(undefined),
                               undefined.size() == 1 ? "is" : "are");
        }
    }
    if (save_error) out << std::format("Warning: not saved: {}.\n", *save_error);
}

// Returns false when the loop should stop.
bool run_command(std::ostream& out, session::Session& session, std::string_view command,
                 GraphPage& page, std::string_view home) {
    if (command == ":quit" || command == ":q") return false;
    // The command name, and what follows it after spaces or tabs.
    const std::size_t name_end = command.find_first_of(" \t");
    const std::string_view name = command.substr(0, name_end);
    if (name == ":mode") {
        mode_command(out, session, name_end == command.npos ? "" : trim(command.substr(name_end)));
    } else if (command == ":help") {
        out << kHelp;
    } else if (command == ":history") {
        print_history(out, session);
    } else if (command == ":vars") {
        print_variables(out, session);
    } else if (command == ":funcs") {
        print_functions(out, session);
    } else if (name == ":table") {
        table_command(out, session, command);
    } else if (name == ":graph") {
        graph_command(out, session, command, page, home);
    } else if (name == ":window") {
        window_command(out, session, command);
    } else if (command == ":open") {
        open_command(out, page, home);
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
    // Count columns, not bytes: π takes 2 bytes but 1 column, and 中 takes 2 columns
    // (char_width). Before the part marked, each character becomes as many spaces as it is
    // wide, except a tab, which stays a tab so that it lines up with the tab above it. The
    // part itself gets a ^ for each column, and at least one.
    std::string marks = "  ";
    int width = 0;
    for (std::size_t i = 0; i < end;) {
        const expr::Utf8Char c = expr::decode_utf8(input, i);
        const int columns = char_width(c.code_point);
        if (i >= begin) {
            width += columns;
        } else if (input[i] == '\t') {
            marks += '\t';
        } else {
            marks.append(static_cast<std::size_t>(columns), ' ');
        }
        i += c.length;
    }
    marks.append(static_cast<std::size_t>(std::max(width, 1)), '^');
    return std::format("  {}\n{}\n", input, marks);
}

void print_error(std::ostream& out, std::string_view input, const expr::Error& error,
                 const session::Session& session) {
    if (!error.in_function) {
        out << "Error: " << error.message << '\n' << error_marker(input, error.span);
        return;
    }
    const auto& [digit, x] = *error.in_function;
    const expr::Function& function = session.functions().at(digit);
    const std::string definition = expr::definition_text(digit, function);
    const std::size_t text_begin = definition.size() - function.text.size();
    out << std::format("Error: {}, in {} with x = {}\n", error.message, expr::function_name(digit),
                       x_text(x, session))
        << error_marker(definition, {text_begin + error.span.begin, text_begin + error.span.end});
}

void print_function_error(std::ostream& out, char digit, const expr::Error& error,
                          const session::Session& session) {
    if (error.in_function) return print_error(out, {}, error, session);
    // Too much to calculate: that is not about one place in a function.
    out << std::format("Error: {}, in {}\n", error.message, expr::function_name(digit));
}

std::string x_text(double x, const session::Session& session) {
    return expr::format_for_display(x, {.notation = session.display_mode().notation});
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
    GraphPage page(options.graph_folder, options.open_file);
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
            if (!run_command(out, session, text, page, options.home)) break;
            continue;
        }
        if (const auto definition = expr::find_definition(text)) {
            define_or_delete(out, session, text, *definition);
            continue;
        }
        // Evaluates, with Ans in front if the line starts with an operator (S7), adds a
        // success to the history and saves it; errors change nothing.
        const session::Calculation calculation = session.calculate(text);
        if (!calculation.value) {
            // The error marks a place in the line as calculated, such as "Ans*" for "*".
            print_error(out, calculation.input, calculation.value.error(), session);
            continue;
        }
        out << "= " << result_text(*calculation.value, calculation.as_fraction, session) << '\n';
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
