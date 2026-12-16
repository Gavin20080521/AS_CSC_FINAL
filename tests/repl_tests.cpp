// Tests for the read-evaluate-print loop, driven through string streams.

#include <catch2/catch_test_macros.hpp>
#include <cstddef>
#include <filesystem>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>

#include "calc/expr/functions.hpp"
#include "calc/expr/utf8.hpp"
#include "line_editor.hpp"
#include "repl.hpp"
#include "test_files.hpp"

using namespace calc;
using calc::testing::TempDir;

namespace {

// Runs the loop on `input`, with the session saved in `file`.
std::string run(const std::string& input, const std::filesystem::path& file) {
    std::istringstream in(input);
    std::ostringstream out;
    session::Session session = session::Session::open(file);
    const cli::Options options;  // no prompt, as when input comes from a file
    CHECK(cli::run_repl(in, out, session, options) == 0);
    return out.str();
}

// Runs the loop on `input`, starting with no saved calculations.
std::string run(const std::string& input) {
    const TempDir dir;
    return run(input, dir.path() / "session.txt");
}

bool contains(const std::string& text, std::string_view part) {
    return text.find(part) != std::string::npos;
}

// How many times `part` is in `text`.
std::size_t count(const std::string& text, std::string_view part) {
    std::size_t found = 0;
    for (std::size_t pos = text.find(part); pos != std::string::npos;
         pos = text.find(part, pos + part.size())) {
        ++found;
    }
    return found;
}

}  // namespace

TEST_CASE("REPL: a result, an error, then a result again") {
    const std::string out = run("1+2*3\n1+2 junk\n(1+2)*3\n");
    CHECK(contains(out, "= 7\n"));
    CHECK(contains(out, "Error: Unknown name 'junk'\n  1+2 junk\n      ^^^^\n"));
    CHECK(contains(out, "= 9\n"));
    CHECK(out.find("= 7") < out.find("Error"));
    CHECK(out.find("Error") < out.find("= 9"));
}

TEST_CASE("REPL: errors do not stop the loop") {
    const std::string out = run("1/0\n1+\n1e308*10\n2+2\n");
    CHECK(contains(out, "Error: Division by zero\n  1/0\n    ^\n"));
    CHECK(contains(out, "Error: The expression is incomplete\n  1+\n    ^\n"));
    CHECK(contains(out, "Error: Overflow: the result is too large\n  1e308*10\n  ^^^^^^^^\n"));
    CHECK(contains(out, "= 4\n"));
}

// A new Terminal window on macOS is 80 columns wide; a longer line would be broken in the
// middle of a word.
TEST_CASE("REPL: every line of :help fits in 80 columns") {
    const std::string out = run(":help\n");
    const std::size_t start = out.find("Type an expression and press Enter");
    REQUIRE(start != std::string::npos);

    std::istringstream help(out.substr(start));
    for (std::string line; std::getline(help, line);) {
        int columns = 0;
        for (std::size_t i = 0; i < line.size();) {
            const expr::Utf8Char c = expr::decode_utf8(line, i);
            columns += cli::char_width(c.code_point);
            i += c.length;
        }
        INFO(line);
        CHECK(columns <= 80);
    }
}

TEST_CASE("REPL: commands and blank lines") {
    CHECK(contains(run("1+1\n:quit\n2+2\n"), "= 2\n"));
    CHECK_FALSE(contains(run("1+1\n:quit\n2+2\n"), "= 4"));
    CHECK_FALSE(contains(run(":q\n2+2\n"), "= 4"));
    CHECK(contains(run(":help\n"), ":quit"));
    CHECK(contains(run(":history\n"), "No calculations yet.\n"));

    const std::string unknown = run(":bogus\n3*3\n");
    CHECK(contains(unknown, "Error: Unknown command ':bogus'. Type :help to see the commands.\n"));
    CHECK(contains(unknown, "= 9\n"));

    const std::string blank = run("\n   \n\t\n4*4\n");
    CHECK(contains(blank, "= 16\n"));
    CHECK_FALSE(contains(blank, "Error"));
}

TEST_CASE("REPL: echo_input prints each line after a prompt, as a terminal shows it") {
    const TempDir dir;
    cli::Options options;
    options.echo_input = true;
    const auto run_echo = [&](const std::string& input) {
        std::istringstream in(input);
        std::ostringstream out;
        session::Session session = session::Session::open(dir.path() / "session.txt");
        CHECK(cli::run_repl(in, out, session, options) == 0);
        return out.str();
    };

    // Blank lines and spaces are shown as they were read; nothing after :quit is read.
    CHECK(run_echo("1+1\n\n  2*3 \n1/0\n:quit\n4*4\n")
              .ends_with("'.\n"
                         "> 1+1\n= 2\n"
                         "> \n"
                         ">   2*3 \n= 6\n"
                         "> 1/0\nError: Division by zero\n  1/0\n    ^\n"
                         "> :quit\n"));
    // A line over the length limit is shown up to the limit, then rejected.
    CHECK(contains(run_echo(std::string(1001, '1') + "\n"),
                   "> " + std::string(1000, '1') +
                       "\nError: Input is too long: 1001 characters (the limit is 1000)\n"));
}

TEST_CASE("REPL: a line over the length limit is rejected") {
    const std::string out = run(std::string(1001, '1') + "\n5-1\n");
    CHECK(contains(out, "Error: Input is too long: 1001 characters (the limit is 1000)\n"));
    CHECK(contains(out, "= 4\n"));
}

TEST_CASE("read_line keeps at most the limit and removes a trailing \\r") {
    std::istringstream in("abc\r\nxyz\n\nlast");
    const std::optional<cli::InputLine> first = cli::read_line(in, 10);
    REQUIRE(first.has_value());
    CHECK(first->text == "abc");
    CHECK(first->length == 3);
    CHECK(cli::read_line(in, 10)->text == "xyz");
    CHECK(cli::read_line(in, 10)->text.empty());
    CHECK(cli::read_line(in, 10)->text == "last");  // no line break at the very end
    CHECK_FALSE(cli::read_line(in, 10).has_value());

    std::istringstream big(std::string(50, 'x') + "\r\nnext\n");
    const std::optional<cli::InputLine> long_line = cli::read_line(big, 10);
    REQUIRE(long_line.has_value());
    CHECK(long_line->text == std::string(10, 'x'));
    CHECK(long_line->length == 50);
    CHECK(cli::read_line(big, 10)->text == "next");

    std::istringstream edge(std::string(10, 'y') + "\r\n");
    const std::optional<cli::InputLine> at_limit = cli::read_line(edge, 10);
    REQUIRE(at_limit.has_value());
    CHECK(at_limit->text == std::string(10, 'y'));
    CHECK(at_limit->length == 10);
}

TEST_CASE("error_marker points at the error") {
    CHECK(cli::error_marker("1+2 junk", {4, 8}) == "  1+2 junk\n      ^^^^\n");
    CHECK(cli::error_marker("1+", {2, 2}) == "  1+\n    ^\n");
    CHECK(cli::error_marker("\t1+x", {3, 4}) == "  \t1+x\n  \t  ^\n");
    // One mark for one character, even when the character takes two bytes in UTF-8.
    CHECK(cli::error_marker("2\xC3\x97"
                            "3",
                            {1, 3}) ==
          "  2\xC3\x97"
          "3\n   ^\n");
    // Columns, not bytes (step 13): π takes 2 bytes and 1 column, 中 3 bytes and 2 columns.
    CHECK(cli::error_marker("π+☃", {3, 6}) == "  π+☃\n    ^\n");
    CHECK(cli::error_marker("2中3", {1, 4}) == "  2中3\n   ^^\n");
    CHECK(cli::error_marker("中+", {4, 4}) == "  中+\n     ^\n");
}

TEST_CASE("REPL: the history is saved and restored after a restart") {
    const TempDir dir;
    const std::filesystem::path file = dir.path() / "session.txt";
    const std::string first = run("1+2*3\n1+2 junk\n(1+2)*3\n:history\n", file);
    CHECK(contains(first, "Calculations will be saved in '" + file.string() + "'.\n"));
    CHECK(contains(first, "  1. 1+2*3 = 7\n  2. (1+2)*3 = 9\n"));

    const std::string second = run(":history\n2*(3+4)\n", file);
    CHECK(contains(
        second, "Restored 2 calculations from '" + file.string() + "' (:history lists them).\n"));
    CHECK(contains(second, "  1. 1+2*3 = 7\n  2. (1+2)*3 = 9\n"));

    const std::string third = run(":history\n", file);
    CHECK(contains(third, "Restored 3 calculations"));
    CHECK(contains(third, "  3. 2*(3+4) = 14\n"));
}

TEST_CASE("REPL: Ans, and a line that starts with an operator (R10, S7)") {
    const TempDir dir;
    const std::filesystem::path file = dir.path() / "session.txt";
    const std::string first = run("Ans\n3*4\nAns+1\n*2\n-2\n*\n:history\n", file);
    CHECK(contains(first, "= 0\n= 12\n= 13\n= 26\n= -2\n"));
    // The error marks a place in the line as calculated, which starts with Ans.
    CHECK(contains(first, "Error: The expression is incomplete\n  Ans*\n      ^\n"));
    CHECK(contains(first, "  3. Ans+1 = 13\n  4. Ans*2 = 26\n  5. -2 = -2\n"));

    // After a restart, Ans is the last result of the run before (U8.3).
    CHECK(contains(run("Ans\n+1\n", file), "= -2\n= -1\n"));
    CHECK(contains(run(":help\n"), "*2 is Ans*2"));

    // The Ans in front counts toward the length limit: 1000 characters read, 1003 calculated.
    const std::string longest = "*" + std::string(999, '1') + "\n";
    CHECK(contains(run(longest),
                   "Error: Input is too long: 1003 characters (the limit is 1000)\n  Ans*1"));
}

TEST_CASE("REPL: variables, -> and :vars (R11, S8)") {
    const TempDir dir;
    const std::filesystem::path file = dir.path() / "session.txt";
    const std::string first =
        run(":vars\n5->A\nA^2\n0.5->b\n2->B\n3*4\n->x\n:vars\nb*x\n:history\n", file);
    CHECK(contains(first, "No variables yet. Store a value with ->, as in 5->A.\n"));
    CHECK(contains(first, "= 5\n= 25\n= 0.5\n= 2\n= 12\n= 12\n"));
    CHECK(contains(first, "A = 5\nB = 2\nb = 0.5\nx = 12\n"));  // A to Z, then a to z
    CHECK(contains(first, "= 6\n"));
    CHECK(contains(first, "  1. 5->A = 5\n"));
    CHECK(contains(first, "  6. Ans->x = 12\n"));  // as calculated (S7)

    // After a restart, the variables are back (U9.3), and the start says so.
    const std::string second = run("A*B\n:vars\n", file);
    CHECK(contains(second, "Restored 7 calculations and 4 variables from '" + file.string() +
                               "' (:history and :vars list them).\n"));
    CHECK(contains(second, "= 10\nA = 5\n"));

    // A file with a variable and no calculations, which :recover can leave behind.
    const TempDir other;
    const std::filesystem::path only_one = other.path() / "session.txt";
    {
        session::Session session = session::Session::open(only_one);
        REQUIRE(session.calculate("5->A").value == 5);
    }
    std::string text = calc::testing::read_file(only_one);
    text.erase(text.find("entry"), text.find("end") - text.find("entry"));
    text.replace(text.find("end 2"), 5, "end 1");
    calc::testing::write_file(only_one, text);
    CHECK(contains(run("A\n", only_one), "Restored 1 variable from '" + only_one.string() +
                                             "' (:vars lists them).\n= 5\n"));

    const std::string help = run(":help\n");
    CHECK(contains(help, ":vars"));
    CHECK(contains(help, "5->A stores 5 in A"));
    CHECK(contains(help, "->A stores the last result in A"));
}

TEST_CASE("REPL: >Frac shows a result as a fraction (step 11)") {
    const TempDir dir;
    const std::filesystem::path file = dir.path() / "session.txt";
    const std::string first =
        run("0.75>Frac\nAns*4\n1/3->A>Frac\n:vars\npi>Frac\n>Frac\n:mode fix 2\n0.75>Frac\n2/3\n"
            "pi>Frac\n:history\n",
            file);
    // A fraction if there is one close enough, and otherwise the number as usual. Ans and
    // the variables keep the number (U11.3).
    CHECK(contains(first, "= 3/4\n= 3\n= 1/3\nA = 0.3333333333\n= 3.141592654\n= 3.141592654\n"));
    // In FIX 2, a fraction looks the same, and a number with no fraction has 2 decimals.
    CHECK(contains(first, "= 3/4\n= 0.67\n= 3.14\n"));
    // :history shows a line with >Frac as a fraction again, and the rest in the mode of now.
    CHECK(contains(first,
                   "  1. 0.75>Frac = 3/4\n  2. Ans*4 = 3.00\n  3. 1/3->A>Frac = 1/3\n"
                   "  4. pi>Frac = 3.14\n  5. Ans>Frac = 3.14\n"));
    // After a restart too: the history keeps each line with its >Frac.
    CHECK(contains(run(":history\n", file), "  1. 0.75>Frac = 3/4\n"));

    const std::string errors = run("0.75>frac\n(0.75>Frac)\n");
    CHECK(contains(errors,
                   "Error: Unknown name '>frac' (names are case-sensitive: did you mean "
                   "'>Frac'?)\n  0.75>frac\n      ^^^^^\n"));
    CHECK(contains(errors,
                   "Error: '>Frac' can only come at the end of the line, as in 1/4+1/2>Frac\n"
                   "  (0.75>Frac)\n       ^^^^^\n"));
    const std::string help = run(":help\n");
    CHECK(contains(help, "0.75>Frac shows 3/4"));
    CHECK(contains(help, "and >Frac shows it"));
}

TEST_CASE("REPL: functions are defined with =, used, listed and deleted (step 15)") {
    const TempDir dir;
    const std::filesystem::path file = dir.path() / "session.txt";
    const std::string first =
        run(":funcs\nY1=x^2-2\nY1(3)\n  y2 = 2Y1 \nY2(3)\nY0=x\n:funcs\nAns\nY0=\nY0=\n:history\n",
            file);
    CHECK(contains(first,
                   "No functions yet. Define one with =, as in Y1=x^2-2.\nY1 = x^2-2\n= 7\n"
                   "Y2 = 2Y1\n= 14\nY0 = x\n"));
    CHECK(contains(first, "Y1 = x^2-2\nY2 = 2Y1\nY0 = x\n"));  // Y0 last, as on a TI-84
    // A definition is not a calculation: Ans is still 14, and the history does not have it.
    CHECK(contains(first,
                   "= 14\nDeleted: Y0 = x\n"
                   "Error: Y0 is not defined, so there is nothing to delete.\n"
                   "  1. Y1(3) = 7\n  2. Y2(3) = 14\n  3. Ans = 14\n"));
    CHECK_FALSE(contains(first, "Not saved"));

    // After a restart, the functions are back (U15.3), and the start says so.
    const std::string second = run("Y2(2)\n5->A\n", file);
    CHECK(contains(second, "Restored 3 calculations and 2 functions from '" + file.string() +
                               "' (:history and :funcs list them).\n= 4\n"));
    CHECK(contains(run("", file), "Restored 5 calculations, 1 variable and 2 functions from '" +
                                      file.string() +
                                      "' (:history, :vars and :funcs list them).\n"));
    const TempDir other;
    const std::filesystem::path only_function = other.path() / "session.txt";
    CHECK(contains(run("Y1=x\n", only_function), "Calculations will be saved in"));
    CHECK(contains(run("", only_function), "Restored 1 function from '" + only_function.string() +
                                               "' (:funcs lists them).\n"));

    const std::string help = run(":help\n");
    CHECK(contains(help, "Y1=x^2-2 defines Y1"));
    CHECK(contains(help, ":funcs"));
}

TEST_CASE("REPL: a mistake in a definition keeps the function as it was (step 15)") {
    const std::string out = run("Y1=x^2\nY1=x^^2\ny1 =  (x+^2\nY1(3)\nY12=x\n");
    CHECK(contains(out, "Error: Missing a number before '^'\n  Y1=x^^2\n       ^\n"));
    // The ')' missing at the end is added, as in a calculation (S4), and the line is shown
    // with it.
    CHECK(contains(out, "Error: Missing a number before '^'\n  y1 =  (x+^2)\n           ^\n"));
    CHECK(contains(out, "= 9\n"));
    CHECK(contains(out,
                   "Error: Unknown function 'Y12' (the functions are Y1 to Y9 and Y0)\n"
                   "  Y12=x\n  ^^^\n"));
    CHECK(contains(run("Y1=2(x+1\nY1(2\n"), "Y1 = 2(x+1)\n= 6\n"));

    // With the ')' added, the text can be longer than the line may be.
    const std::string longest = "Y1=(" + std::string(995, ' ') + "x";
    REQUIRE(longest.size() == 1000);
    CHECK(contains(run(longest + "\nY1(2)\n"), "x)\n= 2\n"));
    const std::string nested = "Y1=" + std::string(60, '(') + std::string(936, ' ') + "x";
    REQUIRE(nested.size() == 1000);
    CHECK(contains(run(nested + "\n"),
                   "Error: Input is too long: 1057 characters (the limit is 1000)\n  Y1=((("));
}

TEST_CASE("REPL: names in a definition that have no value yet are listed (step 15)") {
    const std::string out = run("Y1=sn(x)\nY2=A*Y3\n3->A\nY3=A*x\nY2(2)\nY4=Y4(x)+1\n");
    CHECK(contains(out, "Y1 = sn(x)\nNote: s and n are not defined yet.\n"));
    CHECK(contains(out, "Y2 = A*Y3\nNote: A and Y3 are not defined yet.\n"));
    CHECK(contains(out, "= 3\nY3 = A*x\n= 18\n"));  // both have a value now: no note
    CHECK(out.ends_with("Y4 = Y4(x)+1\n"));         // an error only when it is used
    CHECK(contains(run("Y1=2b\n"), "Y1 = 2b\nNote: b is not defined yet.\n"));
}

TEST_CASE("REPL: an error in a function shows its definition (step 15)") {
    const std::string out =
        run("Y3=1/x\nY3(0)\nY4=π/Y3(x-2)+√(x)\nY4(2)\nY4(-1)\nY3(1/0)\nY5=2Y5\n1+Y5(3)\n");
    CHECK(contains(out, "Error: Division by zero, in Y3 with x = 0\n  Y3 = 1/x\n         ^\n"));
    // The mark counts columns: π and √ are one each.
    CHECK(contains(out,
                   "Error: A negative number has no real square root, in Y4 with x = -1\n"
                   "  Y4 = π/Y3(x-2)+√(x)\n                   ^\n"));
    // A mistake in the argument is in the line itself.
    CHECK(contains(out, "Error: Division by zero\n  Y3(1/0)\n       ^\n"));
    CHECK(contains(out,
                   "Error: Circular reference: Y5 uses itself, in Y5 with x = 3\n"
                   "  Y5 = 2Y5\n        ^^\n"));

    // x is never rounded by FIX, so that it explains the error, but it is in SCI or ENG.
    const std::string fix = run("Y1=sqrt(x)\n:mode fix 2\nY1(-0.004)\n:mode sci\nY1(-0.004)\n");
    CHECK(contains(fix, "real square root, in Y1 with x = -0.004\n"));
    CHECK(contains(fix, "real square root, in Y1 with x = -4e-3\n"));

    CHECK(contains(run("Y1=x^2\nY1\n"),
                   "Error: Y1 = x^2 is a function: write Y1(2) for its value at x = 2\n  Y1\n"
                   "  ^^\n"));
}

TEST_CASE("REPL: functions that are not saved are reported at the end (step 15)") {
    const TempDir dir;
    const std::filesystem::path file = dir.path() / "session.txt";
    session::Session first = session::Session::open(file);  // like a calc that stays open
    for (const char digit : {'1', '2'}) {
        auto function = expr::make_function("x");
        REQUIRE(function.has_value());
        REQUIRE_FALSE(first.set_function(digit, *function).has_value());
    }
    CHECK(contains(run("Y1=\nY3=2x\nY3(1)\n", file),
                   "Not saved: 1 calculation, the deletion of Y1 and the function Y3 from this "
                   "run, because another calc program is using '" +
                       file.string() + "'.\n"));
    CHECK_FALSE(contains(run("Y3=x\nY3=\nY1=x\n", file), "Not saved"));  // as in the file

    // A save that fails is reported at once, too.
    const TempDir failing;
    std::filesystem::create_directory(failing.path() / "session.txt.tmp");
    const std::string out = run("Y1=x\n", failing.path() / "session.txt");
    CHECK(contains(out, "Y1 = x\nWarning: not saved: cannot create '"));
    CHECK(contains(out, "Not saved: the function Y1 from this run, because saving to '"));
}

TEST_CASE("REPL: a damaged file's functions are counted, and come back with :recover") {
    const TempDir dir;
    const std::filesystem::path file = dir.path() / "session.txt";
    run("Y1=x^2\nY2=2x\n1+1\n", file);
    std::string text = calc::testing::read_file(file);
    text.replace(text.find("1+1"), 3, "1+2");  // the checksum no longer matches
    calc::testing::write_file(file, text);
    const std::string out = run("Y1(3)\nY2=3x\n:recover\nY1(3)+Y2(1)\n", file);
    CHECK(contains(out, "  :recover  to keep the 2 functions from the file"));
    CHECK(contains(out, "Error: Y1 is not defined"));  // not until :recover
    CHECK(contains(out, "Saved 2 functions in '" + file.string() + "'; saving is on again.\n"));
    CHECK(contains(out, "= 12\n"));  // Y1 from the file, Y2 from this run
}

TEST_CASE("REPL: a damaged file's variables are counted, and come back with :recover") {
    const TempDir dir;
    const std::filesystem::path file = dir.path() / "session.txt";
    {
        session::Session session = session::Session::open(file);
        REQUIRE(session.calculate("5->A").value == 5);
        REQUIRE(session.calculate("2->B").value == 2);
    }
    std::string text = calc::testing::read_file(file);
    text.replace(text.find("2->B"), 4, "2->C");  // the checksum no longer matches
    calc::testing::write_file(file, text);
    const std::string out = run("A\n7->c\n:recover\nA*c\n", file);
    CHECK(contains(out, "  :recover  to keep the 1 calculation and 2 variables from the file"));
    CHECK(contains(out, "Error: Unknown name 'A'\n"));  // not until :recover
    CHECK(contains(out, "Saved 2 calculations and 3 variables in '" + file.string() +
                            "'; saving is on again.\n"));
    CHECK(contains(out, "= 35\n"));
}

TEST_CASE("REPL: :mode shows and changes the angle mode") {
    const TempDir dir;
    const std::filesystem::path file = dir.path() / "session.txt";
    const std::string first =
        run(":mode\nsin(30)\n:mode deg\nsin(30)\n:mode\n:mode grad\n:mode DEG\n:mode  rad\t\n"
            ":modex\n:mode deg\n",
            file);
    CHECK(contains(first, "Angle mode: RAD (radians). Type :mode deg for degrees.\n"));
    CHECK(contains(first, "= -0.9880316241\n"));  // sin(30) in radians
    CHECK(contains(first, "Angle mode: DEG (degrees).\n= 0.5\n"));
    CHECK(contains(first, "Angle mode: DEG (degrees). Type :mode rad for radians.\n"));
    CHECK(contains(first, "Error: Unknown mode 'grad'. Type :mode to see the modes.\n"));
    CHECK(contains(first, "Error: Unknown mode 'DEG'. Type :mode to see the modes.\n"));
    CHECK(contains(first, "Angle mode: RAD (radians).\n"));  // spaces and tabs around rad
    CHECK(contains(first, "Error: Unknown command ':modex'."));
    CHECK_FALSE(contains(first, "Not saved"));
    CHECK(contains(run(":help\n"), ":mode"));

    // The last change, to degrees, was saved; the next start says so.
    const std::string second = run(":mode\nsin(30)\n", file);
    CHECK(contains(second, "Restored 2 calculations from '" + file.string() +
                               "' (:history lists them).\nAngle mode: DEG (degrees).\n"));
    CHECK(contains(second, "= 0.5\n"));
}

TEST_CASE("REPL: the display mode changes results, :history and :vars (step 10)") {
    const std::string out =
        run("1/3->A\n2/3\n:mode fix 2\n:history\n:vars\nAns*3\n:mode sci\n12345.678\n"
            ":mode eng\n:mode float\n12345\n:mode normal\n:history\n");
    CHECK(contains(out, "= 0.3333333333\n= 0.6666666667\n"));
    CHECK(contains(out,
                   "Display mode: NORMAL FIX 2 (12345.678 is shown as 12345.68).\n"
                   "  1. 1/3->A = 0.33\n  2. 2/3 = 0.67\nA = 0.33\n= 2.00\n"));
    CHECK(contains(out, "Display mode: SCI FIX 2 (12345.678 is shown as 1.23e4).\n= 1.23e4\n"));
    CHECK(contains(out, "Display mode: ENG FIX 2 (12345.678 is shown as 12.35e3).\n"));
    CHECK(contains(out,
                   "Display mode: ENG FLOAT (12345.678 is shown as 12.345678e3).\n"
                   "= 12.345e3\n"));
    // Back to NORMAL FLOAT, every digit is still there.
    CHECK(contains(out,
                   "Display mode: NORMAL FLOAT (12345.678 is shown as 12345.678).\n"
                   "  1. 1/3->A = 0.3333333333\n  2. 2/3 = 0.6666666667\n"
                   "  3. Ans*3 = 2\n  4. 12345.678 = 12345.678\n  5. 12345 = 12345\n"));
}

TEST_CASE("REPL: :mode lists the modes, and explains a wrong one") {
    const std::string out =
        run(":mode\n:mode fix\n:mode fix 10\n:mode fix2\n:mode fix x\n:mode SCI\n"
            ":mode sci eng\n:mode fix  9\t\n:mode\n");
    CHECK(contains(out,
                   "Angle mode: RAD (radians). Type :mode deg for degrees.\n"
                   "Display mode: NORMAL FLOAT (12345.678 is shown as 12345.678).\n"
                   "  Type :mode normal, :mode sci or :mode eng for the notation,\n"
                   "  and :mode float or :mode fix 0 to :mode fix 9 for the decimals.\n"));
    CHECK(count(out,
                "Error: Type :mode fix and the number of decimals, 0 to 9, as in :mode "
                "fix 2.\n") == 4);
    CHECK(contains(out, "Error: Unknown mode 'SCI'. Type :mode to see the modes.\n"));
    CHECK(contains(out, "Error: Unknown mode 'sci eng'. Type :mode to see the modes.\n"));
    // Spaces and tabs around the number are fine.
    CHECK(count(out, "Display mode: NORMAL FIX 9 (12345.678 is shown as 12345.67800).\n") == 2);
    const std::string help = run(":help\n");
    CHECK(contains(help, "how results are written (normal, sci, eng)"));
    CHECK(contains(help, "(float, fix 0 to fix 9), as in :mode sci. Changes are saved."));
}

TEST_CASE("REPL: the display mode is restored, and reported at the start and at the end") {
    const TempDir dir;
    const std::filesystem::path file = dir.path() / "session.txt";
    CHECK_FALSE(contains(run(":mode sci\n:mode fix 2\n:mode deg\n", file), "Not saved"));
    const std::string second = run("12345.678\n", file);
    CHECK(contains(second, "Calculations will be saved in '" + file.string() +
                               "'.\nAngle mode: DEG (degrees).\n"
                               "Display mode: SCI FIX 2 (12345.678 is shown as 1.23e4).\n"
                               "= 1.23e4\n"));

    // Another program holds the lock, so nothing is saved.
    const TempDir other;
    const std::filesystem::path locked = other.path() / "session.txt";
    session::Session first = session::Session::open(locked);  // like a calc that stays open
    CHECK(contains(run(":mode eng\n", locked),
                   "Not saved: the display mode (ENG FLOAT) from this run, because another calc "
                   "program is using '" +
                       locked.string() + "'.\n"));
    CHECK(contains(run(":mode deg\n:mode fix 3\n1+1\n", locked),
                   "Not saved: 1 calculation, the angle mode (DEG) and the display mode (NORMAL "
                   "FIX 3) from this run"));
    CHECK_FALSE(contains(run(":mode eng\n:mode normal\n", locked), "Not saved"));
}

TEST_CASE("REPL: an angle mode that is not saved is reported at the end") {
    const TempDir dir;
    const std::filesystem::path file = dir.path() / "session.txt";
    session::Session first = session::Session::open(file);  // like a calc that stays open

    const std::string mode_only = run(":mode deg\n", file);
    CHECK(contains(mode_only, "Angle mode: DEG (degrees).\n"));
    CHECK(contains(mode_only,
                   "Not saved: the angle mode (DEG) from this run, because another calc program "
                   "is using '" +
                       file.string() + "'.\n"));

    const std::string both = run(":mode deg\nsin(30)\n", file);
    CHECK(contains(both, "Not saved: 1 calculation and the angle mode (DEG) from this run"));

    const std::string changed_back = run(":mode deg\n:mode rad\n", file);
    CHECK_FALSE(contains(changed_back, "Not saved"));
}

TEST_CASE("REPL: messages write the home folder as ~") {
    const TempDir home;
    const std::filesystem::path file = home.path() / ".local" / "share" / "calc" / "session.txt";
    std::filesystem::create_directories(file.parent_path());
    cli::Options options;
    options.home = home.path().string();
    const auto run_at_home = [&](const std::string& input) {
        std::istringstream in(input);
        std::ostringstream out;
        session::Session session = session::Session::open(file);
        CHECK(cli::run_repl(in, out, session, options) == 0);
        return out.str();
    };

    CHECK(contains(run_at_home("6*7\n"),
                   "Calculations will be saved in '~/.local/share/calc/session.txt'.\n"));
    CHECK(
        contains(run_at_home(""), "Restored 1 calculation from '~/.local/share/calc/session.txt'"));

    // A damaged file there, and the backup that :recover makes of it.
    calc::testing::write_file(file, "hello\n");
    const std::string recovered = run_at_home(":recover\n");
    CHECK(
        contains(recovered, "Warning: the session file '~/.local/share/calc/session.txt' cannot"));
    CHECK(contains(recovered,
                   "The damaged file is now '~/.local/share/calc/session.txt.damaged-1'.\n"
                   "Saved 0 calculations in '~/.local/share/calc/session.txt'; saving is on "
                   "again.\n"));
}

TEST_CASE("REPL: a damaged session file is kept until :recover") {
    const TempDir dir;
    const std::filesystem::path file = dir.path() / "session.txt";
    // Line 3 says that (1+2)*3 is 8, under the checksum of the line that says 9.
    const std::string damaged =
        "calc-session 2\nentry\t7\t1+2*3\t742e6575\nentry\t8\t(1+2)*3\t8fd75cdc\nend 2\n";
    calc::testing::write_file(file, damaged);

    const std::string warned = run("4*4\n", file);
    CHECK(contains(warned, "Warning: the session file '" + file.string() +
                               "' cannot be used (line 3: the checksum does not match).\n"));
    CHECK(contains(warned, "  :recover  to keep the 1 calculation from the file"));
    CHECK(contains(warned, "= 16\n"));
    CHECK(contains(warned, "Not saved: 1 calculation from this run"));
    CHECK(calc::testing::read_file(file) == damaged);

    const std::string recovered = run("5*5\n:recover\n:history\n", file);
    CHECK(contains(recovered, "The damaged file is now '" + file.string() + ".damaged-1'.\n"));
    CHECK(contains(recovered,
                   "Saved 2 calculations in '" + file.string() + "'; saving is on again.\n"));
    CHECK(contains(recovered, "  1. 1+2*3 = 7\n  2. 5*5 = 25\n"));
    CHECK_FALSE(contains(recovered, "Not saved"));
    CHECK(contains(run(":history\n", file), "Restored 2 calculations"));
}

TEST_CASE("REPL: :recover and :reset when the file is fine") {
    const std::string out = run(":recover\n:reset\n1+1\n");
    CHECK(contains(out,
                   "Error: The session file is fine. :recover is only for a file that "
                   "cannot be used.\n"));
    CHECK(contains(out,
                   "Error: The session file is fine. :reset is only for a file that "
                   "cannot be used.\n"));
    CHECK(contains(out, "= 2\n"));
}

TEST_CASE("REPL: a failed save is reported after the result and at the end") {
    const TempDir dir;
    std::filesystem::create_directory(dir.path() / "session.txt.tmp");  // blocks the save
    const std::string out = run("1+1\n", dir.path() / "session.txt");
    CHECK(contains(out, "= 2\nWarning: not saved: cannot create '"));
    CHECK(contains(out, "Not saved: 1 calculation from this run, because saving to '"));
}

TEST_CASE("REPL: a second program on the same file is told that it cannot save") {
    const TempDir dir;
    const std::filesystem::path file = dir.path() / "session.txt";
    session::Session first = session::Session::open(file);  // like a calc that stays open
    REQUIRE(first.calculate("1+1").value == 2);

    const std::string out = run("2+2\n:recover\n:reset\n", file);
    CHECK(contains(
        out, "Warning: another calc program is using the session file '" + file.string() + "'.\n"));
    CHECK(contains(out, "Restored 1 calculation from '"));
    CHECK(contains(out, "= 4\n"));
    CHECK(contains(out,
                   "Error: :recover cannot be used: this program cannot write the "
                   "session file"));
    CHECK(contains(out, "Error: :reset cannot be used"));
    CHECK(contains(out,
                   "Not saved: 1 calculation from this run, because another calc program "
                   "is using '" +
                       file.string() + "'.\n"));
    CHECK(calc::testing::read_file(file) == "calc-session 2\nentry\t2\t1+1\t3c01a9c9\nend 1\n");
}

TEST_CASE("REPL: a folder given as the session file is reported and never changed") {
    const TempDir dir;
    const std::filesystem::path folder = dir.path() / "u1dir";
    std::filesystem::create_directory(folder);
    const std::string name = "'" + folder.string() + "'";

    const std::string out = run("1+1\n:reset\n:recover\n", folder);
    CHECK(contains(out, "Warning: " + name +
                            " is a folder, not a regular file, so it cannot be the session "
                            "file.\nThis program can calculate, but it will not save anything."));
    CHECK_FALSE(contains(out, "Calculations will be saved"));
    CHECK(contains(out, "= 2\n"));
    CHECK(contains(out, "Error: :reset cannot be used: " + name +
                            " is a folder, not a regular file. Nothing was renamed or saved.\n"));
    CHECK(contains(out, "Error: :recover cannot be used: " + name));
    CHECK(contains(out, "Not saved: 1 calculation from this run, because " + name +
                            " is a folder, not a regular file.\n"));
    CHECK(std::filesystem::is_directory(folder));
    CHECK_FALSE(std::filesystem::exists(dir.path() / "u1dir.damaged-1"));
}

TEST_CASE("REPL: no write access is reported at the start and at the end") {
    const TempDir dir;
    const std::string out = run("1+1\n", dir.path() / "missing-folder" / "session.txt");
    CHECK(contains(out, "Warning: cannot get write access to the session file '"));
    CHECK_FALSE(contains(out, "Calculations will be saved"));
    CHECK(contains(out, "= 2\n"));
    CHECK(contains(out,
                   "Not saved: 1 calculation from this run, because this program has no "
                   "write access to '"));
}
