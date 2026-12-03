// Tests for the read-evaluate-print loop, driven through string streams.

#include <catch2/catch_test_macros.hpp>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>

#include "repl.hpp"

using namespace calc;

namespace {

std::string run(const std::string& input) {
    std::istringstream in(input);
    std::ostringstream out;
    const cli::Options options;  // no prompt, as when input comes from a file
    CHECK(cli::run_repl(in, out, options) == 0);
    return out.str();
}

bool contains(const std::string& text, std::string_view part) {
    return text.find(part) != std::string::npos;
}

}  // namespace

TEST_CASE("REPL: a result, an error, then a result again") {
    const std::string out = run("1+2*3\n1+2 junk\n(1+2)*3\n");
    CHECK(contains(out, "= 7\n"));
    CHECK(contains(out, "Error: Unexpected text 'junk'\n  1+2 junk\n      ^^^^\n"));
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

TEST_CASE("REPL: commands and blank lines") {
    CHECK(contains(run("1+1\n:quit\n2+2\n"), "= 2\n"));
    CHECK_FALSE(contains(run("1+1\n:quit\n2+2\n"), "= 4"));
    CHECK_FALSE(contains(run(":q\n2+2\n"), "= 4"));
    CHECK(contains(run(":help\n"), ":quit"));

    const std::string unknown = run(":bogus\n3*3\n");
    CHECK(contains(unknown, "Error: Unknown command ':bogus'. Type :help to see the commands.\n"));
    CHECK(contains(unknown, "= 9\n"));

    const std::string blank = run("\n   \n\t\n4*4\n");
    CHECK(contains(blank, "= 16\n"));
    CHECK_FALSE(contains(blank, "Error"));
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
}
