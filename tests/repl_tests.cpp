// Tests for the read-evaluate-print loop, driven through string streams.

#include <catch2/catch_test_macros.hpp>
#include <cstddef>
#include <expected>
#include <filesystem>
#include <format>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "calc/expr/functions.hpp"
#include "calc/expr/utf8.hpp"
#include "calc/session/crc32.hpp"
#include "calc/session/session.hpp"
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

TEST_CASE("REPL: :table shows functions for many x (step 16)") {
    const std::string out = run("Y1=x^2-2\nY2=1/x\n:table Y1 Y2 from -2 to 2 step 0.5\n");
    // The points of the numbers are under each other, and so are the places where an integer
    // would have one. A cell with no value does not matter to the others.
    CHECK(contains(out,
                   "Y2 = 1/x\n"
                   "  x     Y1     Y2\n"
                   "  -2     2     -0.5\n"
                   "  -1.5   0.25  -0.6666666667\n"
                   "  -1    -1     -1\n"
                   "  -0.5  -1.75  -2\n"
                   "   0    -2     ERROR\n"
                   "   0.5  -1.75   2\n"
                   "   1    -1      1\n"
                   "   1.5   0.25   0.6666666667\n"
                   "   2     2      0.5\n"
                   "Y2, x = 0: Division by zero\n"));

    // Every part can be left out (A1 of step 16).
    CHECK(run(":table\n").ends_with("No functions yet. Define one with =, as in Y1=x^2-2.\n"));
    const std::string all = run("Y0=x\nY1=2x\n:table\n");
    CHECK(contains(all, "  x   Y1  Y0\n   0   0   0\n   1   2   1\n"));  // Y0 comes last
    CHECK(all.ends_with("\n  10  20  10\n"));
    const std::string same = all.substr(all.find("  x "));
    for (const std::string_view command :
         {":table Y1 Y0", ":table y1,y0", ":table\tY1 , Y0 Y1 ", ":table from 0", ":table step 1",
          ":table to 10 step 2/2 from 0", ":table Y1 Y0 from0 to10", ":table step -1 to (4+6"}) {
        INFO("command: " << command);
        CHECK(run(std::format("Y0=x\nY1=2x\n{}\n", command)).ends_with("\n" + same));
    }
    CHECK(contains(run("Y1=x\n:table from 2 to 0\n"), "  x  Y1\n  2  2\n  1  1\n  0  0\n"));
    // The numbers of the range are expressions, with the same Ans, variables and functions.
    CHECK(contains(run("Y1=x\n4->A\n:table from Y1(A) to Ans+1 step 2^-1\n"),
                   "  x    Y1\n  4    4\n  4.5  4.5\n  5    5\n"));
    CHECK(contains(run("Y1=sin(x)\n:mode deg\n:table from 0 to 90 step 30\n"),
                   "  x   Y1\n   0  0\n  30  0.5\n  60  0.8660254038\n  90  1\n"));
}

TEST_CASE("REPL: the numbers of a table are in the display mode (step 16)") {
    const std::string out =
        run("Y1=sqrt(x)/100\n:mode fix 2\n:table from -0.005 to 1 step 0.335\n:mode sci\n"
            ":table from 1 to 101 step 50\n:mode float\n:table from 0 to 1e-5 step 1e-5\n");
    // FIX does not round the x, so that the rows can be told apart.
    CHECK(contains(out,
                   "  x       Y1\n  -0.005  ERROR\n   0.33   0.01\n   0.665  0.01\n   1      "
                   "0.01\nY1, x = -0.005: "));
    CHECK(contains(out, "  x       Y1\n  1e0     1.00e-2\n  5.1e1   7.14e-2\n  1.01e2  1.00e-1\n"));
    CHECK(contains(out, "  x     Y1\n  0     0\n  1e-5  3.16227766e-5\n"));
}

TEST_CASE("REPL: a wide table is split, and the x come again (step 16)") {
    // Y1 to Y5 with the same `text`, and a table with one row, x.
    const auto table_of = [](std::string_view text, int x) {
        std::string input;
        for (const char digit : std::string_view("12345")) {
            input += std::format("Y{}={}\n", digit, text);
        }
        const std::string out = run(input + std::format(":table from {0} to {0}\n", x));
        return out.substr(out.find("\n  x ") + 1);
    };
    // The x and five columns of "-0.3333333333" are 2 + 3 + 5 * (2 + 13) = 80 wide: they fit.
    const std::string fits = table_of("x/30", -10);
    CHECK(fits.find('\n') < 80);
    CHECK(count(fits, "\n") == 2);
    const std::string row = fits.substr(fits.find('\n') + 1);
    CHECK(row.size() == 80 + 1);  // with the line break
    // With an x that is one wider, the last column comes below.
    CHECK(table_of("x/300", -100)
              .ends_with("\n  -100  -0.3333333333  -0.3333333333  -0.3333333333  -0.3333333333\n"
                         "\n  x     Y5\n  -100  -0.3333333333\n"));
}

TEST_CASE("REPL: why a table has no value (step 16)") {
    const std::string out =
        run("Y1=1/x+ln(x)\nY2=Y1(x-1)\nY3=A*x\nY4=2Y4\n:table from -1 to 2\n:table Y3\n");
    // One line for each reason: the first x, and how many more there are.
    CHECK(contains(out,
                   "   2  1.193147181  1\n"
                   "Y1, x = -1: ln(x) needs x greater than 0\n"
                   "Y1, x = 0: Division by zero\n"
                   "Y2, x = -1 and 1 more: ln(x) needs x greater than 0\n"
                   "Y2, x = 1: Division by zero\n"
                   // A mistake in a function is shown like in a line, and the other functions
                   // have their columns all the same.
                   "Error: Unknown name 'A', in Y3 with x = -1\n  Y3 = A*x\n       ^\n"
                   "Error: Circular reference: Y4 uses itself, in Y4 with x = -1\n  Y4 = 2Y4\n"
                   "        ^^\nError: "));
    CHECK(out.ends_with("Error: Unknown name 'A', in Y3 with x = 0\n  Y3 = A*x\n       ^\n"));

    // Too much to calculate: there is no place to mark.
    std::string input = "Y1=x\n";
    for (const auto& [name, other] : {std::pair{"Y2", "Y1"}, {"Y3", "Y2"}, {"Y4", "Y3"}}) {
        input += std::string(name) + "=0";
        for (int i = 0; i < 99; ++i) input += std::format("+{}", other);
        input += '\n';
    }
    CHECK(contains(run(input + ":table Y4 Y1 to 1\n"),
                   "  x  Y1\n  0  0\n  1  1\nError: Too much to calculate: functions are used more "
                   "than 10000 times, in Y4\n"));
    CHECK(run(input + ":table Y3\n")
              .ends_with("Error: Too much to calculate: functions are used more than 100000 times "
                         "in all (make the table shorter)\n"));
}

TEST_CASE("REPL: mistakes in a :table command (step 16)") {
    struct Case {
        std::string_view command;
        std::string_view message;
        std::string_view mark;  // the line under the command
    };
    const std::string_view example = "(write it as in :table Y1 Y2 from -2 to 2 step 0.5)";
    const std::vector<Case> cases = {
        {":table Y2", "Y2 is not defined (define it first, as in Y2=x^2)", "       ^^"},
        {":table Y12", "Unknown function 'Y12' (the functions are Y1 to Y9 and Y0)", "       ^^^"},
        {":table x^2 from 0", "Unexpected 'x^2'", "       ^^^"},
        {":table -2 2 0.5", "Unexpected '-2'", "       ^^"},
        {":table Y1(x)", "Unexpected 'Y1(x)'", "       ^^^^^"},
        {":table Y1 From 0", "Unexpected 'From'", "          ^^^^"},
        {":table Y1 total 0", "Unexpected 'total'", "          ^^^^^"},
        {":table Y1 from", "Missing a number after 'from'", "              ^"},
        {":table Y1 from to 5", "Missing a number after 'from'", "              ^"},
        {":table from 1 from 2", "'from' is given twice", "              ^^^^"},
        {":table Y1 to 5 step 1/0", "Division by zero", "                      ^"},
        {":table Y1 to (2+", "Missing a number before ')'", "                ^"},
        // Without the ')' that calc adds: the mark stays inside the number.
        {":table from 1/(1-1 to 5", "Division by zero", "              ^^^^"},
        {":table Y1 to B", "Unknown name 'B'", "             ^"},
        {":table Y1 to 2->A", "A number here cannot be stored", "             ^^^^"},
        {":table Y1 to 1/3>Frac", "A number here cannot be stored", "             ^^^^^^^^"},
        {":table Y1 to 9 step 1-1", "The step cannot be 0", "          ^^^^^^^^^^^^^"},
        {":table Y1 to 1000", "Too many rows: a table has at most 1000", "          ^^^^^^^"},
    };
    for (const Case& c : cases) {
        const std::string out = run(std::format("Y1=x\n{}\n", c.command));
        INFO("command: " << c.command << "\noutput: " << out);
        CHECK(contains(out, std::format("Error: {}", c.message)));
        CHECK(out.ends_with(std::format("\n  {}\n  {}\n", c.command, c.mark)));
        if (c.message.starts_with("Unexpected")) CHECK(contains(out, example));
    }
    // A mistake in a function that the range uses is marked in that function.
    CHECK(contains(run("Y1=1/x\n:table to Y1(0)\n"),
                   "Error: Division by zero, in Y1 with x = 0\n  Y1 = 1/x\n         ^\n"));
    CHECK(contains(run(":tables\n"), "Error: Unknown command ':tables'"));
}

TEST_CASE("REPL: a table is not a calculation (step 16)") {
    const TempDir dir;
    const std::filesystem::path file = dir.path() / "session.txt";
    run("Y1=x\n5->x\n7\n", file);
    const std::string before = calc::testing::read_file(file);
    const std::string out = run(":table to 3\n:history\nAns\nx\n", file);
    CHECK(contains(out, "  3  3\n  1. 5->x = 5\n  2. 7 = 7\n= 7\n= 5\n"));
    run(":table to 3\n", file);
    CHECK(contains(calc::testing::read_file(file), "end 6"));  // only Ans and x were added
    CHECK(contains(before, "end 4"));
    CHECK(contains(run(":help\n"), ":table"));
}

// Runs the loop on `input` as at a terminal: :graph opens its page. `opened` gets each file that
// is opened; nothing is really shown. Everything is in the folder `dir`.
std::string run_with_page(const std::string& input, const std::filesystem::path& dir,
                          std::vector<std::filesystem::path>& opened,
                          const std::string& open_problem = {}) {
    std::istringstream in(input);
    std::ostringstream out;
    session::Session session = session::Session::open(dir / "session.txt");
    cli::Options options;
    options.home = dir.string();
    options.graph_folder = dir / "data" / "calc";  // does not exist yet
    options.open_file = [&](const std::filesystem::path& path) -> std::expected<void, std::string> {
        opened.push_back(path);
        if (!open_problem.empty()) return std::unexpected(open_problem);
        return {};
    };
    CHECK(cli::run_repl(in, out, session, options) == 0);
    return out.str();
}

TEST_CASE("REPL: :graph draws functions and opens one page for all graphs (step 17)") {
    const TempDir dir;
    const std::filesystem::path folder = dir.path() / "data" / "calc";
    std::vector<std::filesystem::path> opened;
    const std::string out =
        run_with_page(":graph\n:open\nY1=x^2-2\nY2=1/x\n:graph Y1\n:graph\n:open\nAns\n:history\n",
                      dir.path(), opened);
    CHECK(contains(out,
                   "No functions yet. Define one with =, as in Y1=x^2-2.\n"
                   "Error: There is no graph yet. Draw one, as in :graph Y1\n"));
    CHECK(contains(out,
                   "Graph of Y1: x from -10 to 10, y from -10 to 10\n"
                   "Opened ~/data/calc/graph.html: it will show each new graph by itself.\n"
                   "Graph of Y1 and Y2: x from -10 to 10, y from -10 to 10\n"
                   "The open page shows it (:open opens the page again).\n"
                   "Opened ~/data/calc/graph.html\n"
                   "= 0\n  1. Ans = 0\n"));  // not a calculation
    // Opened by the first :graph and by :open, but not by the second :graph.
    CHECK(opened == std::vector{folder / "graph.html", folder / "graph.html"});
    // The picture is the last graph, and its number is in graph.js, where the page looks.
    const std::string svg = calc::testing::read_file(folder / "graph.svg");
    CHECK(contains(svg, "id=\"Y2\""));
    CHECK(calc::testing::read_file(folder / "graph.js") ==
          std::format("drawn(\"{:08x}\")\n", session::crc32(svg)));
    const std::string page = calc::testing::read_file(folder / "graph.html");
    CHECK(page.starts_with("<!doctype html>"));
    CHECK(contains(page, "graph.svg?"));
    CHECK(contains(page, "graph.js?"));
    CHECK(contains(page, "function drawn("));

    // When the page cannot be opened, the picture is there all the same, and the next graph tries
    // again.
    opened.clear();
    const std::string failed =
        run_with_page(":graph Y1\n:graph Y2\n", dir.path(), opened, "cannot start 'open'");
    CHECK(contains(failed,
                   "Warning: the page was not opened: cannot start 'open'. The picture is "
                   "~/data/calc/graph.svg\n"));
    CHECK(opened.size() == 2);
}

TEST_CASE("REPL: without a terminal, :graph only writes the picture (step 17)") {
    const TempDir dir;
    std::istringstream in("Y1=x\n:graph Y1\n:open\n");
    std::ostringstream out;
    session::Session session = session::Session::open(dir.path() / "session.txt");
    cli::Options options;
    options.graph_folder = dir.path();
    CHECK(cli::run_repl(in, out, session, options) == 0);
    const std::string picture = (dir.path() / "graph.svg").string();
    CHECK(contains(out.str(), "y from -10 to 10\nThe picture is " + picture +
                                  "\nThe last graph is " + picture + "\n"));
    CHECK(std::filesystem::exists(dir.path() / "graph.svg"));
    CHECK_FALSE(std::filesystem::exists(dir.path() / "graph.html"));

    // With no folder at all (HOME is not set), a file name is needed. run() has none.
    CHECK(
        contains(run("Y1=x\n:graph\n"), "Error: There is no folder for the picture, because HOME"));
    const std::string file = (dir.path() / "mine.svg").string();
    CHECK(contains(run("Y1=x\n:graph as " + file + "\n"), "Saved as " + file + "\n"));
    CHECK(std::filesystem::exists(dir.path() / "mine.svg"));

    // A folder that cannot be written to.
    calc::testing::write_file(dir.path() / "a-file", "");
    options.graph_folder = dir.path() / "a-file";
    std::istringstream again(":graph Y1\n");
    std::ostringstream problem;
    CHECK(cli::run_repl(again, problem, session, options) == 0);
    CHECK(contains(problem.str(), "Warning: not shown: cannot create the folder '"));
}

TEST_CASE("REPL: :graph ... as saves the picture in a file of its own (step 17)") {
    const TempDir dir;
    std::vector<std::filesystem::path> opened;
    const auto graph = [&](const std::string& command) {
        return run_with_page("Y1=x^2\nY2=x\n" + command + "\n", dir.path(), opened);
    };
    const std::string folder = dir.path().string() + "/";
    const auto content = [&](const std::string& name) {
        return calc::testing::read_file(dir.path() / name);
    };
    // It is shown, too. ".svg" is added if it is missing, and ~ is the home folder.
    CHECK(contains(graph(":graph Y1 as " + folder + "one.svg"),
                   "y from -10 to 10\nSaved as ~/one.svg\nOpened ~/data/calc/graph.html"));
    CHECK(content("one.svg") == content("data/calc/graph.svg"));
    CHECK(contains(content("one.svg"), "id=\"Y1\""));
    CHECK(contains(graph(":graph as ~/both"), "Graph of Y1 and Y2: "));
    CHECK(contains(content("both.svg"), "id=\"Y2\""));
    CHECK(contains(graph(":graph Y2 as \"~/my graph.svg\""), "Saved as ~/my graph.svg\n"));
    CHECK(contains(content("my graph.svg"), "id=\"Y2\""));
    // A picture that calc drew is replaced.
    CHECK(contains(graph(":graph Y2 as ~/one.svg"), "Saved as ~/one.svg\n"));
    CHECK_FALSE(contains(content("one.svg"), "id=\"Y1\""));

    // Anything else stays as it is, and nothing is drawn.
    calc::testing::write_file(dir.path() / "notes.svg", "<svg>mine</svg>");
    opened.clear();
    CHECK(contains(graph(":graph Y1 as ~/notes.svg"),
                   "is already there, and calc did not draw it, so it stays as it is\n"
                   "  :graph Y1 as ~/notes.svg\n               ^^^^^^^^^^^\n"));
    CHECK(content("notes.svg") == "<svg>mine</svg>");
    std::filesystem::create_directory(dir.path() / "folder.svg");
    CHECK(contains(graph(":graph Y1 as ~/folder.svg"), "folder.svg' is already there"));
    CHECK(
        contains(graph(":graph Y1 as ~/a.png"),
                 "Error: The picture is an SVG file, so its name must end in .svg, not '.png'\n"));
    CHECK(contains(graph(":graph Y1 as"),
                   "Error: Missing a file name after 'as', as in :graph Y1 as parabola.svg\n"
                   "  :graph Y1 as\n              ^\n"));
    CHECK(contains(graph(":graph Y1 as ~/"), "Error: '~/' is not the name of a file\n"));
    CHECK(opened.empty());
    CHECK(contains(graph(":graph Y1 as ~/none/a.svg"), "Warning: not saved: cannot create '"));
}

TEST_CASE("REPL: what :graph says about functions that cannot be seen (step 17)") {
    const std::string functions =
        "Y1=50+x\nY2=sqrt(-1-x^2)\nY3=100\nY4=Y4+1\nY5=x\nY6=1e300x^2+1e300\nY7=41+x/4\n";
    const TempDir dir;
    std::vector<std::filesystem::path> opened;
    const std::string out = run_with_page(functions + ":graph\n", dir.path(), opened);
    CHECK(contains(out, "Graph of Y1, Y2, Y3, Y5, Y6 and Y7: "));
    CHECK(
        contains(out,
                 "Note: Y1 is not in the window: its values are from 40 to 60. It is in "
                 ":window -10 10 40 60\n"
                 "Note: Y2 has no value for any x from -10 to 10: A negative number has no real "
                 "square root\n"
                 "Note: Y3 is not in the window: its value is 100. It is in :window -10 10 99 101\n"
                 "Note: Y6 is not in the window: its values are from 1e300 to 1.01e302. It is in "
                 ":window -10 10 0 2e302\n"
                 "Note: Y7 is not in the window: its values are from 38.5 to 43.5. It is in "
                 ":window -10 10 38 44\n"
                 "Error: Circular reference: Y4 uses itself, in Y4 with x = -10\n  Y4 = Y4+1\n"
                 "       ^^\n"));
    // The window that a note names shows the function.
    CHECK_FALSE(
        contains(run_with_page(":window -10 10 38 44\n:graph Y7\n", dir.path(), opened), "Note"));
    // With nothing but mistakes, nothing is drawn or opened.
    opened.clear();
    const std::string mistake = run_with_page(":graph Y4\n", dir.path(), opened);
    CHECK_FALSE(contains(mistake, "Graph of"));
    CHECK(contains(mistake, "Error: Circular reference"));
    CHECK(opened.empty());

    std::string many = "Y1=x\nY2=Y1";
    for (int i = 1; i < 166; ++i) many += "+Y1";
    CHECK(contains(run_with_page(many + "\n:graph Y2\n", dir.path(), opened),
                   "Error: Too much to calculate: functions are used more than 100000 times in all "
                   "(draw fewer functions at once)\n"));
    CHECK(contains(run("Y1=x\n:graph Y1 has x\n"), "Error: Unexpected 'has' ("));  // not "as"
    CHECK(contains(
        run("Y1=x\n:graph x^2\n:graph Y9\n"),
        "Error: Unexpected 'x^2' (write it as in :graph Y1 Y2)\n  :graph x^2\n         ^^^\n"
        "Error: Y9 is not defined (define it first, as in Y9=x^2)\n  :graph Y9\n         "
        "^^\n"));
}

TEST_CASE("REPL: :window shows and changes the window of graphs (step 17)") {
    const TempDir dir;
    const std::filesystem::path file = dir.path() / "session.txt";
    const std::string out = run(
        ":window\n:window -5 5 -3 3\n2->A\n:window -A*pi, 2pi, -1.5,1.5\n:window -2pi, 2pi, -1.5, "
        "Ans\n:mode fix 1\n:window 0 0.25 0 1\n",
        file);
    CHECK(contains(out,
                   "Window: x from -10 to 10, y from -10 to 10\n"
                   "  Type :window and four numbers to change it, x from and to, then y, as in\n"));
    CHECK(contains(out, "Window: x from -5 to 5, y from -3 to 3\n= 2\n"));
    CHECK(contains(out, "Error: A window has four numbers, not 3: "));
    CHECK(contains(out, "Window: x from -6.283185307 to 6.283185307, y from -1.5 to 2\n"));
    CHECK(contains(out, "Window: x from 0 to 0.25, y from 0 to 1\n"));  // not rounded by FIX
    // After a restart it is the same, and :window standard goes back.
    const std::string second = run(":window\n:window standard\n", file);
    CHECK(contains(second, "Window: x from 0 to 0.25, y from 0 to 1\n"));
    CHECK(contains(second, "Window: x from -10 to 10, y from -10 to 10\n"));
    CHECK_FALSE(contains(second, "Not saved"));
    CHECK(contains(run(":window\n", file), "Window: x from -10 to 10, y"));

    struct Case {
        std::string_view command;
        std::string_view message;
        std::string_view mark;
    };
    const std::vector<Case> cases = {
        {":window 1 2 3", "A window has four numbers, not 3: ", "        ^^^^^"},
        {":window -2 pi 2 pi -1 1",
         "A window has four numbers, not 6: ", "        ^^^^^^^^^^^^^^^"},
        {":window 5 -5 0 1", "x must go from a smaller to a larger number", "        ^^^^^^^^"},
        {":window 0 1 1 1", "y must go from a smaller to a larger number", "        ^^^^^^^"},
        {":window 0 1 2 1/0", "Division by zero", "                ^"},
        {":window 0 1, B, 2", "Unknown name 'B'", "             ^"},
        {":window normal", "A window has four numbers, not 1: ", "        ^^^^^^"},
    };
    for (const Case& c : cases) {
        const std::string wrong = run(std::format("{}\n:window\n", c.command));
        INFO("command: " << c.command << "\noutput: " << wrong);
        CHECK(contains(wrong, std::format("Error: {}", c.message)));
        CHECK(contains(wrong,
                       std::format("\n  {}\n  {}\nWindow: x from -10 to 10, ", c.command, c.mark)));
    }
    CHECK(contains(run(":windows\n"), "Error: Unknown command ':windows'"));

    // Not saved: another program has the session file.
    session::Session first = session::Session::open(file);
    CHECK(
        contains(run(":window 0 1 0 1\n", file), "Not saved: the window from this run, because "));
    const std::string help = run(":help\n");
    for (const std::string_view command : {":graph", ":window", ":open"})
        CHECK(contains(help, command));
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
