// Tests for the session file format, and for saving, restoring and recovering a session.

#include <sys/stat.h>  // mkfifo

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <cstddef>
#include <filesystem>
#include <format>
#include <numbers>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "calc/session/crc32.hpp"
#include "calc/session/file_lock.hpp"
#include "calc/session/session.hpp"
#include "calc/session/session_file.hpp"
#include "test_files.hpp"

using namespace calc::session;
using calc::expr::AngleMode;
using calc::expr::DisplayMode;
using calc::expr::Function;
using calc::expr::Functions;
using calc::expr::Notation;
using calc::expr::Variables;
using calc::graph::Window;
using calc::testing::read_file;
using calc::testing::TempDir;
using calc::testing::write_file;
namespace fs = std::filesystem;

namespace {

// 1+2*3 = 7 and (1+2)*3 = 9 in the format that calc writes, version 2. The last field of
// each entry line is its checksum: the CRC-32 of the text before it (Python's zlib.crc32
// gives the same values).
const std::string kTwoEntries =
    "calc-session 2\n"
    "entry\t7\t1+2*3\t742e6575\n"
    "entry\t9\t(1+2)*3\t8fd75cdc\n"
    "end 2\n";

// The same file with a wrong result on line 3 (8 instead of 9) under the old checksum.
const std::string kDamaged =
    "calc-session 2\n"
    "entry\t7\t1+2*3\t742e6575\n"
    "entry\t8\t(1+2)*3\t8fd75cdc\n"
    "end 2\n";

// The same in version 1, the format before 2026-12-08: no types and no checksums.
const std::string kVersion1 = "calc-session 1\n7\t1+2*3\n9\t(1+2)*3\nend 2\n";
const std::string kVersion1Damaged = "calc-session 1\n7\t1+2*3\n8\t(1+2)*3\nend 2\n";

// One line of version 2 with the right checksum: `body`, a tab, the checksum, a line break.
std::string line(std::string_view body) { return std::format("{}\t{:08x}\n", body, crc32(body)); }

// The function whose text is `text`, which must be valid.
Function function(std::string_view text) {
    calc::expr::Result<Function> result = calc::expr::make_function(text);
    INFO("text: " << text);
    REQUIRE(result.has_value());
    return std::move(*result);
}

// The functions with these digits and texts, and the other way round: the digit and the text
// of each function, in the order of Functions (Y1 to Y9, then Y0). Two functions with the same
// text are the same function, so tests compare these.
using Texts = std::vector<std::pair<char, std::string>>;
Functions functions_of(const Texts& definitions) {
    Functions all;
    for (const auto& [digit, text] : definitions) all[digit] = function(text);
    return all;
}
Texts texts(const Functions& functions) {
    Texts all;
    for (const auto& [digit, f] : functions) all.emplace_back(digit, f.text);
    return all;
}

struct DamageCase {
    std::string text;
    std::string problem;
    std::size_t good_entries;  // entries on lines that still pass their own checks
};

// Whether `text` has `whole_line` as one of its lines (with its line break).
bool contains_line(std::string_view text, std::string_view whole_line) {
    return text.find(whole_line) != std::string_view::npos;
}

void check_damage(const std::vector<DamageCase>& cases) {
    for (const DamageCase& c : cases) {
        INFO("text: " << c.text);
        const Parsed parsed = parse_text(c.text);
        CHECK(parsed.problem.value_or("(no problem)") == c.problem);
        CHECK(parsed.entries.size() == c.good_entries);
    }
}

}  // namespace

TEST_CASE("CRC-32: the published check values") {
    CHECK(crc32("") == 0U);
    CHECK(crc32("123456789") == 0xCBF43926U);  // the standard check value of this CRC
    CHECK(crc32("The quick brown fox jumps over the lazy dog") == 0x414FA339U);
    CHECK(crc32("\xFF") == 0xFF000000U);  // a byte over 127 counts as 255, not as -1
    CHECK(crc32("entry\t7\t1+2*3") != crc32("entry\t8\t1+2*3"));  // one digit changed
}

TEST_CASE("Session file: the format") {
    const std::vector<Entry> two = {{"1+2*3", 7}, {"(1+2)*3", 9}};
    CHECK(to_text(two, AngleMode::Radians, {}, {}, {}, {}) == kTwoEntries);
    CHECK(to_text({}, AngleMode::Radians, {}, {}, {}, {}) == "calc-session 2\nend 0\n");
    // A checksum always has 8 digits, with zeros in front when needed.
    const std::vector<Entry> one = {{"4+4", 8}};
    CHECK(to_text(one, AngleMode::Radians, {}, {}, {}, {}) ==
          "calc-session 2\nentry\t8\t4+4\t0010870c\nend 1\n");

    const Parsed parsed = parse_text(kTwoEntries);
    CHECK_FALSE(parsed.problem.has_value());
    CHECK(parsed.entries == two);
}

TEST_CASE("Session file: results are read back exactly") {
    // Each value is computed here in the same way as the calculator computes it.
    const std::vector<Entry> entries = {
        {"0.1+0.2", 0.1 + 0.2},          // written as 0.30000000000000004
        {"1/3", 1.0 / 3.0},              //
        {"-1e308*1.5", -1e308 * 1.5},    // close to the largest double
        {"1e-300/1e10", 1e-300 / 1e10},  // a subnormal result (rule N5)
        {"2 *\t3", 6},                   // a tab inside the expression
    };
    const std::string text = to_text(entries, AngleMode::Radians, {}, {}, {}, {});
    CHECK(text.starts_with("calc-session 2\nentry\t0.30000000000000004\t0.1+0.2\t"));
    const Parsed parsed = parse_text(text);
    CHECK_FALSE(parsed.problem.has_value());
    CHECK(parsed.entries == entries);
}

TEST_CASE("Session file: version 2 does not calculate again") {
    // (1+2)*3 is not 8, and this program cannot calculate 2^3 yet (step 5 adds ^). Both
    // lines are read anyway, because their checksums match: the check does not depend on
    // how calc calculates, which later depends on the angle mode and on variables.
    const std::string text =
        "calc-session 2\n" + line("entry\t8\t(1+2)*3") + line("entry\t8\t2^3") + "end 2\n";
    const Parsed parsed = parse_text(text);
    CHECK_FALSE(parsed.problem.has_value());
    const std::vector<Entry> expected = {{"(1+2)*3", 8}, {"2^3", 8}};
    CHECK(parsed.entries == expected);
}

TEST_CASE("Session file: the angle mode line, written only for degrees") {
    const std::vector<Entry> one = {{"sin(30)", 0.5}};
    // Radians, the default, writes the file as before the angle mode existed.
    CHECK(to_text(one, AngleMode::Radians, {}, {}, {}, {}) ==
          "calc-session 2\nentry\t0.5\tsin(30)\t78bf7c8f\nend 1\n");
    const std::string degrees = to_text(one, AngleMode::Degrees, {}, {}, {}, {});
    CHECK(degrees ==
          "calc-session 2\nmode\tangle\tdeg\t22dbea6f\nentry\t0.5\tsin(30)\t78bf7c8f\nend 2\n");
    CHECK(to_text({}, AngleMode::Degrees, {}, {}, {}, {}) ==
          "calc-session 2\nmode\tangle\tdeg\t22dbea6f\nend 1\n");

    Parsed parsed = parse_text(degrees);
    CHECK_FALSE(parsed.problem.has_value());
    CHECK(parsed.angle_mode == AngleMode::Degrees);
    CHECK(parsed.entries == one);
    // No mode line: radians. Version 1 files never have one.
    CHECK(parse_text(kTwoEntries).angle_mode == AngleMode::Radians);
    CHECK(parse_text(kVersion1).angle_mode == AngleMode::Radians);
    // calc never writes "rad", but reads it, and the mode line may come after entries.
    parsed = parse_text("calc-session 2\n" + line("entry\t7\t1+2*3") + line("mode\tangle\trad") +
                        "end 2\n");
    CHECK_FALSE(parsed.problem.has_value());
    CHECK(parsed.angle_mode == AngleMode::Radians);
    CHECK(parsed.entries.size() == 1);
}

TEST_CASE("Session file: display mode lines, written only when not NORMAL FLOAT (step 10)") {
    const std::vector<Entry> one = {{"1/3", 1.0 / 3}};
    // NORMAL FLOAT, the default, writes the file as before the display modes existed.
    CHECK(to_text(one, AngleMode::Radians, {}, {}, {}, {}) ==
          "calc-session 2\nentry\t0.3333333333333333\t1/3\ta39eff79\nend 1\n");
    const DisplayMode sci_fix2{.notation = Notation::Scientific, .fix = 2};
    const std::string text = to_text(one, AngleMode::Degrees, sci_fix2, {}, {}, {});
    CHECK(text ==
          "calc-session 2\nmode\tangle\tdeg\t22dbea6f\nmode\tnotation\tsci\t56d6d339\n"
          "mode\tdecimals\t2\t1684620f\nentry\t0.3333333333333333\t1/3\ta39eff79\nend 4\n");
    CHECK(to_text({}, AngleMode::Radians, {.notation = Notation::Engineering}, {}, {}, {}) ==
          "calc-session 2\nmode\tnotation\teng\t1c6b5fb1\nend 1\n");
    CHECK(to_text({}, AngleMode::Radians, {.fix = 0}, {}, {}, {}) ==
          "calc-session 2\nmode\tdecimals\t0\tf88a0323\nend 1\n");

    const Parsed parsed = parse_text(text);
    CHECK_FALSE(parsed.problem.has_value());
    CHECK(parsed.display_mode == sci_fix2);
    CHECK(parsed.angle_mode == AngleMode::Degrees);
    CHECK(parsed.entries == one);
    // No display mode lines: NORMAL FLOAT. Version 1 files never have them.
    CHECK(parse_text(kTwoEntries).display_mode == DisplayMode{});
    CHECK(parse_text(kVersion1).display_mode == DisplayMode{});
    // calc never writes normal or float, but reads them, also after an entry.
    const Parsed defaults =
        parse_text("calc-session 2\n" + line("mode\tdecimals\tfloat") + line("entry\t7\t1+2*3") +
                   line("mode\tnotation\tnormal") + "end 3\n");
    CHECK_FALSE(defaults.problem.has_value());
    CHECK(defaults.display_mode == DisplayMode{});
    CHECK(parse_text("calc-session 2\n" + line("mode\tdecimals\t9") + "end 1\n").display_mode.fix ==
          9);
}

TEST_CASE("Session file: a wrong display mode line is damage, but a good one is still used") {
    const std::string seven = line("entry\t7\t1+2*3");
    const std::string sci = line("mode\tnotation\tsci");
    const std::string fix2 = line("mode\tdecimals\t2");
    check_damage({
        {"calc-session 2\n" + sci + sci + seven + "end 3\n", "line 3: the notation is given twice",
         1},
        {"calc-session 2\n" + sci + line("mode\tnotation\tnormal") + "end 2\n",
         "line 3: the notation is given twice", 0},
        {"calc-session 2\n" + fix2 + line("mode\tdecimals\tfloat") + "end 2\n",
         "line 3: the number of decimals is given twice", 0},
        {"calc-session 2\n" + line("mode\tnotation\tSCI") + seven + "end 2\n",
         "line 2: unknown notation 'SCI'", 1},
        {"calc-session 2\n" + line("mode\tnotation") + "end 1\n", "line 2: unknown notation ''", 0},
        {"calc-session 2\n" + line("mode\tdecimals\t10") + "end 1\n",
         "line 2: unknown number of decimals '10'", 0},
        {"calc-session 2\n" + line("mode\tdecimals\t-1") + "end 1\n",
         "line 2: unknown number of decimals '-1'", 0},
        {"calc-session 2\n" + line("mode\tdecimals\tfix 2") + "end 1\n",
         "line 2: unknown number of decimals 'fix 2'", 0},
        {"calc-session 2\n" + line("mode\tdecimals\t") + "end 1\n",
         "line 2: unknown number of decimals ''", 0},
    });

    // The entry on line 4 is damaged, but the mode lines passed their own checks, so they are
    // used: the results look the same as before the damage.
    const Parsed damaged =
        parse_text("calc-session 2\n" + sci + fix2 + "entry\t8\t(1+2)*3\t8fd75cdc\nend 3\n");
    CHECK(damaged.problem == "line 4: the checksum does not match");
    CHECK(damaged.display_mode == DisplayMode{.notation = Notation::Scientific, .fix = 2});
    // The first of two lines for one setting counts; the three settings are separate.
    CHECK(parse_text("calc-session 2\n" + fix2 + line("mode\tdecimals\t5") + "end 2\n")
              .display_mode.fix == 2);
    CHECK_FALSE(parse_text("calc-session 2\n" + line("mode\tangle\tdeg") + sci + fix2 + "end 3\n")
                    .problem.has_value());
}

TEST_CASE("Session file: a var line for each variable that has a value") {
    const std::vector<Entry> one = {{"5->A", 5}};
    const Variables variables = {{'b', 0.5}, {'A', 5}};
    const std::string text = to_text(one, AngleMode::Radians, {}, {}, variables, {});
    // A to Z, then a to z, before the entries.
    CHECK(text == "calc-session 2\n" + line("var\tA\t5") + line("var\tb\t0.5") +
                      line("entry\t5\t5->A") + "end 3\n");
    CHECK(line("var\tA\t7") == "var\tA\t7\t3741e304\n");  // the example in session_file.hpp
    Parsed parsed = parse_text(text);
    CHECK_FALSE(parsed.problem.has_value());
    CHECK(parsed.variables == variables);
    CHECK(parsed.entries == one);
    // Values are read back exactly, and var lines may come anywhere between the first line
    // and the last.
    const Variables third = {{'x', 1.0 / 3}};
    CHECK(parse_text(to_text({}, AngleMode::Degrees, {}, {}, third, {})).variables == third);
    parsed =
        parse_text("calc-session 2\n" + line("entry\t7\t1+2*3") + line("var\tx\t-2") + "end 2\n");
    CHECK_FALSE(parsed.problem.has_value());
    CHECK(parsed.variables == Variables{{'x', -2}});
    // No variables: no var lines, so the file is as before variables existed.
    CHECK(to_text(one, AngleMode::Radians, {}, {}, {}, {}) ==
          "calc-session 2\n" + line("entry\t5\t5->A") + "end 1\n");
    CHECK(parse_text(kTwoEntries).variables.empty());
}

TEST_CASE("Session file: a wrong var line is damage, and the good ones are kept") {
    const std::string a = line("var\tA\t5");
    check_damage({
        {"calc-session 2\n" + line("var\te\t5") + "end 1\n", "line 2: 'e' cannot be a variable", 0},
        {"calc-session 2\n" + line("var\tAB\t5") + "end 1\n", "line 2: 'AB' cannot be a variable",
         0},
        {"calc-session 2\n" + line("var\t1\t5") + "end 1\n", "line 2: '1' cannot be a variable", 0},
        {"calc-session 2\n" + line("var\tA") + "end 1\n",
         "line 2: there is no tab between the variable and its value", 0},
        {"calc-session 2\n" + line("var\tA\tfive") + "end 1\n",
         "line 2: the value is not a valid number", 0},
        {"calc-session 2\n" + a + line("var\tA\t6") + "end 2\n",
         "line 3: the variable A is given twice", 0},
    });
    // For :recover: every var line that passes its own checks, the first one for a letter.
    const Parsed parsed = parse_text("calc-session 2\n" + a + "var\tB\t2\t00000000\n" +
                                     line("var\tA\t6") + line("var\tc\t3") + "end 4\n");
    CHECK(parsed.problem == "line 3: the checksum does not match");
    CHECK(parsed.variables == Variables{{'A', 5}, {'c', 3}});
}

TEST_CASE("Session file: a func line for each function that is defined (step 15)") {
    const std::vector<Entry> one = {{"Y1(2)", 2}};
    const Variables variables = {{'A', 7}};
    const Functions functions = functions_of({{'0', "πx"}, {'2', "2 Y1\t+ A"}, {'1', "x^2-2"}});
    const std::string text = to_text(one, AngleMode::Radians, {}, {}, variables, functions);
    // Y1 to Y9, then Y0, after the variables and before the entries. The text of a function is
    // written as it was typed, also with a tab or a symbol in it.
    CHECK(text == "calc-session 2\n" + line("var\tA\t7") + line("func\t1\tx^2-2") +
                      line("func\t2\t2 Y1\t+ A") + line("func\t0\tπx") + line("entry\t2\tY1(2)") +
                      "end 5\n");
    // The example in session_file.hpp.
    CHECK(line("func\t1\tx^2-2") == "func\t1\tx^2-2\t8239759f\n");
    const Parsed parsed = parse_text(text);
    CHECK_FALSE(parsed.problem.has_value());
    CHECK(texts(parsed.functions) == texts(functions));
    CHECK(parsed.variables == variables);
    CHECK(parsed.entries == one);
    // No functions: no func lines, so the file is as before functions existed.
    CHECK(to_text(one, AngleMode::Radians, {}, {}, {}, {}) ==
          "calc-session 2\n" + line("entry\t2\tY1(2)") + "end 1\n");
    CHECK(parse_text(kTwoEntries).functions.empty());
    // The names in a function need no value: the file is fine whatever else is in it.
    CHECK_FALSE(parse_text("calc-session 2\n" + line("func\t3\tB*Y9") + "end 1\n").problem);
}

TEST_CASE("Session file: a wrong func line is damage, and the good ones are kept (step 15)") {
    const std::string y1 = line("func\t1\tx^2");
    check_damage({
        {"calc-session 2\n" + line("func\tY1\tx^2") + "end 1\n",
         "line 2: 'Y1' is not the number of a function", 0},
        {"calc-session 2\n" + line("func\t10\tx^2") + "end 1\n",
         "line 2: '10' is not the number of a function", 0},
        {"calc-session 2\n" + line("func\t\tx^2") + "end 1\n",
         "line 2: '' is not the number of a function", 0},
        {"calc-session 2\n" + line("func\t1") + "end 1\n",
         "line 2: there is no tab between the function and its text", 0},
        {"calc-session 2\n" + line("func\t1\t") + "end 1\n",
         "line 2: the function is not valid: The expression is incomplete", 0},
        {"calc-session 2\n" + line("func\t1\tx^^2") + "end 1\n",
         "line 2: the function is not valid: Missing a number before '^'", 0},
        {"calc-session 2\n" + y1 + line("func\t1\tx") + "end 2\n",
         "line 3: the function Y1 is given twice", 0},
    });
    // For :recover: every func line that passes its own checks, the first one for a function.
    const Parsed parsed = parse_text("calc-session 2\n" + y1 + "func\t2\t2x\t00000000\n" +
                                     line("func\t1\tx") + line("func\t0\tx+1") + "end 4\n");
    CHECK(parsed.problem == "line 3: the checksum does not match");
    CHECK(texts(parsed.functions) == Texts{{'1', "x^2"}, {'0', "x+1"}});
}

TEST_CASE("Session file: a wrong mode line is damage, but a good one is still used") {
    const std::string seven = line("entry\t7\t1+2*3");
    const std::string deg = line("mode\tangle\tdeg");
    check_damage({
        {"calc-session 2\n" + deg + deg + seven + "end 3\n",
         "line 3: the angle mode is given twice", 1},
        {"calc-session 2\n" + deg + line("mode\tangle\trad") + "end 2\n",
         "line 3: the angle mode is given twice", 0},
        {"calc-session 2\n" + line("mode\tangle\tgrad") + seven + "end 2\n",
         "line 2: unknown angle mode 'grad'", 1},
        {"calc-session 2\n" + line("mode\tangle") + "end 1\n", "line 2: unknown angle mode ''", 0},
        {"calc-session 2\n" + line("mode\tunit\tdeg") + "end 1\n", "line 2: unknown mode 'unit'",
         0},
        {"calc-session 2\nmode\tangle\tdeg\t00000000\n" + seven + "end 2\n",
         "line 2: the checksum does not match", 1},
        // The 'end' line counts the mode line too.
        {"calc-session 2\n" + deg + seven + "end 1\n",
         "line 4: should be 'end 2', the number of lines between it and line 1", 1},
    });

    // Line 3 is damaged, but the mode line passed its own checks, so it is used: calc does
    // not switch to radians without the user noticing.
    const Parsed damaged =
        parse_text("calc-session 2\n" + deg + "entry\t8\t(1+2)*3\t8fd75cdc\nend 2\n");
    CHECK(damaged.problem == "line 3: the checksum does not match");
    CHECK(damaged.angle_mode == AngleMode::Degrees);
    // The first of two mode lines counts.
    CHECK(parse_text("calc-session 2\n" + deg + line("mode\tangle\trad") + "end 2\n").angle_mode ==
          AngleMode::Degrees);
    // A mode line that fails its own checks gives nothing.
    CHECK(parse_text("calc-session 2\nmode\tangle\tdeg\t00000000\nend 1\n").angle_mode ==
          AngleMode::Radians);
}

TEST_CASE("Session file: every kind of damage is found") {
    const std::string seven = line("entry\t7\t1+2*3");  // 1+2*3 = 7, with its checksum
    const std::string nine = line("entry\t9\t(1+2)*3");
    std::string too_many = "calc-session 2\n";
    for (int i = 0; i < 101; ++i) too_many += line("entry\t1\t1");
    too_many += "end 101\n";

    check_damage({
        {"", "the file is empty", 0},
        {"hello\n", "line 1 is not 'calc-session 2'", 0},
        {"calc-session 3\n" + seven + "end 1\n", "line 1 is not 'calc-session 2'", 1},
        // Windows line breaks: every line ends with '\r', so no line is as calc wrote it.
        {"calc-session 2\r\nentry\t7\t1+2*3\t742e6575\r\nend 1\r\n",
         "line 1 is not 'calc-session 2'", 0},
        // Cut short. The first 40 bytes of kTwoEntries end with the "en" of line 3.
        {kTwoEntries.substr(0, 40),
         "the last line has no line break, so the file may have been cut short", 1},
        {"calc-session 2\n" + seven + nine + "end 2",
         "the last line has no line break, so the file may have been cut short", 2},
        {"calc-session 2\n" + seven + nine,
         "the 'end' line is missing, so the file may have been cut short", 2},
        // A line missing, or in the wrong place.
        {"calc-session 2\n" + seven + "end 2\n",
         "line 3: should be 'end 1', the number of lines between it and line 1", 1},
        {"calc-session 2\n" + seven + "end 1\n" + nine + "end 2\n",
         "line 3: 'end' must be the last line", 2},
        // A changed line: the result, the checksum, or how the checksum is written.
        {kDamaged, "line 3: the checksum does not match", 1},
        {"calc-session 2\nentry\t7\t1+2*3\t742e6576\nend 1\n",
         "line 2: the checksum does not match", 0},
        {"calc-session 2\nentry\t7\t1+2*3\t742E6575\nend 1\n",
         "line 2: the checksum does not match", 0},
        {"calc-session 2\nentry\t7\t1+2*3\nend 1\n", "line 2: the checksum does not match", 0},
        {"calc-session 2\nentry 7 1+2*3 742e6575\nend 1\n", "line 2: there is no checksum", 0},
        // The checksum matches, but calc never writes such a line.
        {"calc-session 2\n" + line("table\t-10\t10") + "end 1\n",
         "line 2: unknown line type 'table'", 0},
        {"calc-session 2\n" + line("entry") + "end 1\n",
         "line 2: there is no tab between the result and the expression", 0},
        {"calc-session 2\n" + line("entry\t7 1+2*3") + "end 1\n",
         "line 2: there is no tab between the result and the expression", 0},
        {"calc-session 2\n" + line("entry\tseven\t1+2*3") + "end 1\n",
         "line 2: the result is not a valid number", 0},
        {"calc-session 2\n" + line("entry\t7\t") + "end 1\n", "line 2: the expression is empty", 0},
        {too_many, "more than 100 calculations", 101},
    });
}

TEST_CASE("Session file: version 1 is still read, and checked by calculating again") {
    const Parsed parsed = parse_text(kVersion1);
    CHECK_FALSE(parsed.problem.has_value());
    const std::vector<Entry> two = {{"1+2*3", 7}, {"(1+2)*3", 9}};
    CHECK(parsed.entries == two);

    check_damage({
        {"calc-session 1\n7\t1+2*3\n9\t(1+2)*3\nend 2",
         "the last line has no line break, so the file may have been cut short", 2},
        {"calc-session 1\n7\t1+2*3\nend 2\n",
         "line 3: should be 'end 1', the number of lines between it and line 1", 1},
        {"calc-session 1\n7 1+2*3\nend 1\n",
         "line 2: there is no tab between the result and the expression", 0},
        {"calc-session 1\nseven\t1+2*3\nend 1\n", "line 2: the result is not a valid number", 0},
        {"calc-session 1\n7\t1+2 junk\nend 1\n",
         "line 2: the expression is not valid: Unknown name 'junk'", 0},
        {kVersion1Damaged, "line 3: the result does not match the expression", 1},
        // After "calc-session 1", every line is checked by the rules of version 1.
        {"calc-session 1\n" + line("entry\t7\t1+2*3") + "end 1\n",
         "line 2: the result is not a valid number", 0},
    });
}

TEST_CASE("Session: saved after each calculation and restored after a restart") {
    TempDir dir;
    const fs::path file = dir.path() / "session.txt";
    {
        Session session = Session::open(file);
        CHECK(session.saving());
        CHECK(session.history().empty());
        CHECK_FALSE(fs::exists(file));  // opening never creates the file

        CHECK(session.calculate("1+2*3").value == 7);
        CHECK(read_file(file) == "calc-session 2\nentry\t7\t1+2*3\t742e6575\nend 1\n");
        CHECK_FALSE(session.calculate("1+2 junk").value.has_value());  // errors are not saved
        CHECK_FALSE(session.calculate("1/0").value.has_value());
        CHECK(session.calculate("(1+2)*3").value == 9);
        CHECK(read_file(file) == kTwoEntries);
        CHECK_FALSE(fs::exists(dir.path() / "session.txt.tmp"));
    }
    const Session restarted = Session::open(file);
    CHECK(restarted.saving());
    CHECK(restarted.restored_count() == 2);
    const std::vector<Entry> expected = {{"1+2*3", 7}, {"(1+2)*3", 9}};
    CHECK(restarted.history() == expected);
}

TEST_CASE("Session: a version 1 file is restored, and the next save writes version 2") {
    TempDir dir;
    const fs::path file = dir.path() / "session.txt";
    write_file(file, kVersion1);
    Session session = Session::open(file);
    CHECK(session.saving());
    CHECK(session.restored_count() == 2);
    CHECK(read_file(file) == kVersion1);  // opening never changes the file

    REQUIRE(session.calculate("4*4").value == 16);
    CHECK(read_file(file) ==
          "calc-session 2\n"
          "entry\t7\t1+2*3\t742e6575\n"
          "entry\t9\t(1+2)*3\t8fd75cdc\n"
          "entry\t16\t4*4\t3f04c2e5\n"
          "end 3\n");
}

TEST_CASE("Session: :recover of a damaged version 1 file saves version 2") {
    TempDir dir;
    const fs::path file = dir.path() / "session.txt";
    write_file(file, kVersion1Damaged);
    Session session = Session::open(file);
    REQUIRE(session.damaged());
    CHECK(session.problem() == "line 3: the result does not match the expression");
    REQUIRE(session.recover().has_value());
    CHECK(read_file(file) == "calc-session 2\nentry\t7\t1+2*3\t742e6575\nend 1\n");
    CHECK(read_file(dir.path() / "session.txt.damaged-1") == kVersion1Damaged);
}

TEST_CASE("Session: only the newest 100 calculations are kept") {
    TempDir dir;
    const fs::path file = dir.path() / "session.txt";
    Session session = Session::open(file);
    for (int i = 1; i <= 101; ++i) REQUIRE(session.calculate(std::to_string(i)).value == i);
    REQUIRE(session.history().size() == kMaxHistory);
    CHECK(session.history().front().input == "2");
    CHECK(session.history().back().input == "101");
    CHECK(Session::open(file).history() == session.history());
}

TEST_CASE("Session: a damaged file is not changed until :recover or :reset") {
    TempDir dir;
    const fs::path file = dir.path() / "session.txt";
    write_file(file, kDamaged);

    Session session = Session::open(file);
    REQUIRE(session.damaged());
    CHECK(session.problem() == "line 3: the checksum does not match");
    CHECK(session.recoverable_count() == 1);
    CHECK(session.history().empty());

    const Calculation calculation = session.calculate("4*4");
    CHECK(calculation.value == 16);
    CHECK_FALSE(calculation.save_error.has_value());  // saving is not even tried
    CHECK(session.history().size() == 1);
    CHECK(read_file(file) == kDamaged);
    CHECK(Session::open(file).damaged());  // the next start finds the same problem
}

TEST_CASE("Session: :recover keeps the good old entries, then this run's") {
    TempDir dir;
    const fs::path file = dir.path() / "session.txt";
    write_file(file, kDamaged);
    Session session = Session::open(file);
    REQUIRE(session.calculate("4*4").value == 16);

    const auto backup = session.recover();
    REQUIRE(backup.has_value());
    CHECK(*backup == dir.path() / "session.txt.damaged-1");
    CHECK(read_file(*backup) == kDamaged);  // the damaged file is kept, byte for byte
    CHECK(session.saving());
    const std::vector<Entry> expected = {{"1+2*3", 7}, {"4*4", 16}};
    CHECK(session.history() == expected);
    CHECK(Session::open(file).history() == expected);

    REQUIRE(session.calculate("5*5").value == 25);  // saving is on again
    CHECK(Session::open(file).history().size() == 3);
    CHECK_FALSE(session.recover().has_value());  // nothing is damaged any more
}

TEST_CASE("Session: :reset keeps only this run's, and never overwrites a backup") {
    TempDir dir;
    const fs::path file = dir.path() / "session.txt";
    write_file(dir.path() / "session.txt.damaged-1", "an older backup\n");
    write_file(file, "not a session file\n");
    Session session = Session::open(file);
    REQUIRE(session.damaged());
    CHECK(session.problem() == "line 1 is not 'calc-session 2'");
    REQUIRE(session.calculate("3*3").value == 9);

    const auto backup = session.reset();
    REQUIRE(backup.has_value());
    CHECK(*backup == dir.path() / "session.txt.damaged-2");
    CHECK(read_file(*backup) == "not a session file\n");
    CHECK(read_file(dir.path() / "session.txt.damaged-1") == "an older backup\n");
    const std::vector<Entry> expected = {{"3*3", 9}};
    CHECK(Session::open(file).history() == expected);
}

TEST_CASE("Session: :recover and :reset do nothing when the file is fine") {
    TempDir dir;
    Session session = Session::open(dir.path() / "session.txt");
    REQUIRE(session.calculate("1+1").value == 2);
    CHECK_FALSE(session.recover().has_value());
    CHECK_FALSE(session.reset().has_value());
    CHECK(session.history().size() == 1);
    CHECK_FALSE(fs::exists(dir.path() / "session.txt.damaged-1"));
}

TEST_CASE("Session: a file that cannot be read counts as damaged") {
    TempDir dir;
    const fs::path file = dir.path() / "session.txt";
    SECTION("a file over 1 MiB") {
        write_file(file, std::string(static_cast<std::size_t>(kMaxFileSize) + 1, '\n'));
        CHECK(Session::open(file).problem() == "the file is larger than 1 MiB");
    }
    SECTION("an empty file") {
        write_file(file, "");
        CHECK(Session::open(file).problem() == "the file is empty");
    }
    CHECK(Session::open(file).damaged());
}

TEST_CASE("Session: a folder is not a session file and is never changed") {
    TempDir dir;
    const fs::path folder = dir.path() / "session.txt";
    fs::create_directory(folder);
    write_file(folder / "inside.txt", "keep me\n");

    Session session = Session::open(folder);
    REQUIRE(session.not_a_file().has_value());
    CHECK(*session.not_a_file() == "a folder");
    CHECK_FALSE(session.saving());
    CHECK_FALSE(session.read_only());  // the lock was not even tried
    CHECK_FALSE(session.damaged());
    CHECK(session.history().empty());

    const Calculation calculation = session.calculate("1+1");
    CHECK(calculation.value == 2);
    CHECK_FALSE(calculation.save_error.has_value());  // saving is not even tried
    CHECK(session.unsaved_count() == 1);

    const auto reset = session.reset();
    REQUIRE_FALSE(reset.has_value());
    CHECK(reset.error() == "'" + folder.string() + "' is a folder, not a regular file");
    CHECK_FALSE(session.recover().has_value());

    CHECK(fs::is_directory(folder));
    CHECK(read_file(folder / "inside.txt") == "keep me\n");
    for (const char* name : {"session.txt.damaged-1", "session.txt.lock", "session.txt.tmp"}) {
        CHECK_FALSE(fs::exists(dir.path() / name));
    }
}

TEST_CASE("Session: other paths that are not regular files are left alone too") {
    TempDir dir;
    const fs::path path = dir.path() / "session.txt";
    SECTION("a symbolic link to a folder") {
        fs::create_directory(dir.path() / "real-folder");
        fs::create_directory_symlink(dir.path() / "real-folder", path);
        CHECK(Session::open(path).not_a_file() == "a folder");
    }
    SECTION("a named pipe") {
        // Reading a named pipe would wait for a writer forever; the session must not try.
        REQUIRE(mkfifo(path.c_str(), 0600) == 0);
        CHECK(Session::open(path).not_a_file() == "a named pipe");
    }
    CHECK_FALSE(fs::exists(dir.path() / "session.txt.lock"));
}

TEST_CASE("Session: :reset does not rename a damaged file that has become a folder") {
    TempDir dir;
    const fs::path file = dir.path() / "session.txt";
    write_file(file, kDamaged);
    Session session = Session::open(file);
    REQUIRE(session.damaged());
    fs::remove(file);  // replaced while the program runs
    fs::create_directory(file);

    const auto reset = session.reset();
    REQUIRE_FALSE(reset.has_value());
    CHECK(reset.error() ==
          "'" + file.string() + "' is now a folder, not a regular file; nothing was renamed");
    CHECK(fs::is_directory(file));
    CHECK_FALSE(fs::exists(dir.path() / "session.txt.damaged-1"));
    CHECK(session.damaged());  // still paused, as before
}

TEST_CASE("Session: a failed save is reported, and the calculation still counts") {
    TempDir dir;
    fs::create_directory(dir.path() / "session.txt.tmp");  // so the temporary file cannot be made
    Session session = Session::open(dir.path() / "session.txt");
    REQUIRE(session.saving());
    const Calculation calculation = session.calculate("1+1");
    CHECK(calculation.value == 2);
    REQUIRE(calculation.save_error.has_value());
    CHECK(calculation.save_error->starts_with("cannot create '"));
    CHECK(session.history().size() == 1);
    CHECK(session.unsaved_count() == 1);
}

TEST_CASE("Session: the angle mode is used, saved at once, and restored") {
    TempDir dir;
    const fs::path file = dir.path() / "session.txt";
    {
        Session session = Session::open(file);
        CHECK(session.angle_mode() == AngleMode::Radians);
        CHECK_FALSE(session.set_angle_mode(AngleMode::Radians).has_value());
        CHECK_FALSE(fs::exists(file));  // the same mode as in the file: nothing to save
        CHECK_FALSE(session.set_angle_mode(AngleMode::Degrees).has_value());
        CHECK(read_file(file) == "calc-session 2\nmode\tangle\tdeg\t22dbea6f\nend 1\n");
        CHECK(session.calculate("sin(30)").value == 0.5);
        CHECK_FALSE(session.angle_mode_unsaved());
    }
    {
        Session session = Session::open(file);
        CHECK(session.angle_mode() == AngleMode::Degrees);
        CHECK(session.restored_count() == 1);
        // Back to radians: the mode line goes, and sin(30) = 0.5 stays as it was calculated.
        CHECK_FALSE(session.set_angle_mode(AngleMode::Radians).has_value());
        CHECK(read_file(file) == "calc-session 2\nentry\t0.5\tsin(30)\t78bf7c8f\nend 1\n");
        CHECK(session.calculate("sin(30)").value == std::sin(30.0));
    }
    // The entries are not calculated again, so the file is not damaged.
    const Session restarted = Session::open(file);
    CHECK(restarted.angle_mode() == AngleMode::Radians);
    CHECK_FALSE(restarted.damaged());
    CHECK(restarted.history().front() == Entry{"sin(30)", 0.5});
}

TEST_CASE("Session: an angle mode that is not saved is known") {
    TempDir dir;
    const fs::path file = dir.path() / "session.txt";
    Session first = Session::open(file);
    Session second = Session::open(file);  // read-only: the first one holds the lock
    REQUIRE(second.read_only());
    CHECK_FALSE(second.set_angle_mode(AngleMode::Degrees).has_value());  // not even tried
    CHECK(second.angle_mode() == AngleMode::Degrees);  // used in this run all the same
    CHECK(second.angle_mode_unsaved());
    CHECK(second.calculate("asin(1)").value == 90);
    CHECK_FALSE(fs::exists(file));
    // Back to the mode in the file: nothing is unsaved any more.
    CHECK_FALSE(second.set_angle_mode(AngleMode::Radians).has_value());
    CHECK_FALSE(second.angle_mode_unsaved());

    // A save that fails is reported.
    TempDir other;
    fs::create_directory(other.path() / "session.txt.tmp");  // the temporary file cannot be made
    Session failing = Session::open(other.path() / "session.txt");
    REQUIRE(failing.saving());
    const std::optional<std::string> error = failing.set_angle_mode(AngleMode::Degrees);
    REQUIRE(error.has_value());
    CHECK(error->starts_with("cannot create '"));
    CHECK(failing.angle_mode_unsaved());
}

TEST_CASE("Session: a damaged file keeps its angle mode, and :recover saves the current one") {
    TempDir dir;
    const fs::path file = dir.path() / "session.txt";
    const std::string damaged =
        "calc-session 2\n" + line("mode\tangle\tdeg") + "entry\t8\t(1+2)*3\t8fd75cdc\nend 2\n";
    write_file(file, damaged);
    Session session = Session::open(file);
    CHECK(session.damaged());
    CHECK(session.angle_mode() == AngleMode::Degrees);  // from the good mode line
    CHECK(session.calculate("asin(1)").value == 90);
    CHECK(read_file(file) == damaged);  // not changed
    REQUIRE(session.recover().has_value());
    CHECK(read_file(file) ==
          "calc-session 2\n" + line("mode\tangle\tdeg") + line("entry\t90\tasin(1)") + "end 2\n");
}

TEST_CASE("Session: the display mode is saved at once, and restored (step 10)") {
    TempDir dir;
    const fs::path file = dir.path() / "session.txt";
    const DisplayMode eng_fix2{.notation = Notation::Engineering, .fix = 2};
    {
        Session session = Session::open(file);
        CHECK(session.display_mode() == DisplayMode{});
        CHECK_FALSE(session.set_display_mode({}).has_value());
        CHECK_FALSE(fs::exists(file));  // the same mode as in the file: nothing to save
        CHECK_FALSE(session.set_display_mode({.notation = Notation::Engineering}).has_value());
        CHECK(read_file(file) == "calc-session 2\nmode\tnotation\teng\t1c6b5fb1\nend 1\n");
        CHECK_FALSE(session.set_display_mode(eng_fix2).has_value());
        CHECK(read_file(file) == "calc-session 2\nmode\tnotation\teng\t1c6b5fb1\n" +
                                     line("mode\tdecimals\t2") + "end 2\n");
        CHECK(session.calculate("1/3").value == 1.0 / 3);  // the exact value in every mode
        CHECK_FALSE(session.display_mode_unsaved());
    }
    {
        Session session = Session::open(file);
        CHECK(session.display_mode() == eng_fix2);
        CHECK(session.history().front() == Entry{"1/3", 1.0 / 3});
        // Back to NORMAL FLOAT: the mode lines go.
        CHECK_FALSE(session.set_display_mode({}).has_value());
        CHECK(read_file(file) ==
              "calc-session 2\n" + line("entry\t0.3333333333333333\t1/3") + "end 1\n");
    }
    CHECK(Session::open(file).display_mode() == DisplayMode{});
}

TEST_CASE("Session: a display mode that is not saved is known") {
    TempDir dir;
    const fs::path file = dir.path() / "session.txt";
    Session first = Session::open(file);
    Session second = Session::open(file);  // read-only: the first one holds the lock
    REQUIRE(second.read_only());
    CHECK_FALSE(second.set_display_mode({.fix = 3}).has_value());  // not even tried
    CHECK(second.display_mode() == DisplayMode{.fix = 3});         // used in this run all the same
    CHECK(second.display_mode_unsaved());
    CHECK_FALSE(second.angle_mode_unsaved());
    CHECK_FALSE(fs::exists(file));
    CHECK_FALSE(second.set_display_mode({}).has_value());
    CHECK_FALSE(second.display_mode_unsaved());

    // A save that fails is reported; the next change of a mode tries again.
    TempDir other;
    const fs::path temporary = other.path() / "session.txt.tmp";
    fs::create_directory(temporary);  // the temporary file cannot be made
    Session failing = Session::open(other.path() / "session.txt");
    REQUIRE(failing.saving());
    const std::optional<std::string> error =
        failing.set_display_mode({.notation = Notation::Scientific});
    REQUIRE(error.has_value());
    CHECK(error->starts_with("cannot create '"));
    CHECK(failing.display_mode_unsaved());
    fs::remove(temporary);
    CHECK_FALSE(failing.set_angle_mode(AngleMode::Radians).has_value());  // no change, but saves
    CHECK_FALSE(failing.display_mode_unsaved());
    CHECK(read_file(other.path() / "session.txt") ==
          "calc-session 2\nmode\tnotation\tsci\t56d6d339\nend 1\n");
}

TEST_CASE("Session: a damaged file keeps its display mode, and :reset saves the current one") {
    TempDir dir;
    const fs::path file = dir.path() / "session.txt";
    const std::string damaged =
        "calc-session 2\n" + line("mode\tnotation\tsci") + "entry\t8\t(1+2)*3\t8fd75cdc\nend 2\n";
    write_file(file, damaged);
    Session session = Session::open(file);
    CHECK(session.damaged());
    CHECK(session.display_mode() == DisplayMode{.notation = Notation::Scientific});
    // A change is used, but not saved while the file is damaged.
    CHECK_FALSE(session.set_display_mode({.notation = Notation::Scientific, .fix = 1}).has_value());
    CHECK(session.display_mode_unsaved());
    CHECK(read_file(file) == damaged);
    REQUIRE(session.reset().has_value());
    CHECK(read_file(file) ==
          "calc-session 2\n" + line("mode\tnotation\tsci") + line("mode\tdecimals\t1") + "end 2\n");
    CHECK_FALSE(session.display_mode_unsaved());
}

TEST_CASE("Session: Ans is the last result, and a line that starts with an operator uses it") {
    TempDir dir;
    const fs::path file = dir.path() / "session.txt";
    {
        Session session = Session::open(file);
        CHECK(session.ans() == 0);  // nothing has been calculated yet
        CHECK(session.calculate("3*4").value == 12);
        CHECK(session.ans() == 12);
        CHECK(session.calculate("Ans+1").value == 13);
        const Calculation times_two = session.calculate("*2");  // S7
        CHECK(times_two.input == "Ans*2");
        CHECK(times_two.value == 26);
        CHECK(session.calculate("-2").value == -2);  // S2: a negative number, not Ans-2
        CHECK(session.calculate("^2").value == 4);   // Ans is one number: (-2)^2

        // An error does not change Ans. Its input is the line as calculated, and the span
        // of the error is a place in that text.
        const Calculation incomplete = session.calculate("*");
        CHECK(incomplete.input == "Ans*");
        REQUIRE_FALSE(incomplete.value.has_value());
        CHECK(incomplete.value.error().span.begin == 4);
        CHECK_FALSE(session.calculate("Ans/0").value.has_value());
        CHECK(session.ans() == 4);

        // The history keeps each line as it was calculated.
        const std::vector<Entry> expected = {
            {"3*4", 12}, {"Ans+1", 13}, {"Ans*2", 26}, {"-2", -2}, {"Ans^2", 4}};
        CHECK(session.history() == expected);
    }
    // Ans comes from the history, so a restart brings it back (U8.3).
    Session restarted = Session::open(file);
    CHECK(restarted.ans() == 4);
    CHECK(restarted.calculate("+1").value == 5);
}

TEST_CASE("Session: a ')' missing at the end of a line is added before calculating (S4)") {
    TempDir dir;
    const fs::path file = dir.path() / "session.txt";
    const std::vector<Entry> expected = {{"2*(3+4)", 14}, {"Ans*(1+1)", 28}};
    {
        Session session = Session::open(file);
        const Calculation closed = session.calculate("2*(3+4");  // U13.1
        CHECK(closed.input == "2*(3+4)");
        CHECK(closed.value == 14);
        CHECK(session.calculate("*(1+1").input == "Ans*(1+1)");  // Ans first (S7), then the )

        // An error shows the line as calculated: its span is a place in that text.
        const Calculation incomplete = session.calculate("(1+");
        CHECK(incomplete.input == "(1+)");
        REQUIRE_FALSE(incomplete.value.has_value());
        CHECK(incomplete.value.error().span.begin == 3);
        CHECK_FALSE(session.calculate("(1+2))").value.has_value());  // a ) too many
        CHECK(session.history() == expected);
    }
    CHECK(Session::open(file).history() == expected);  // the file has the lines as calculated
}

TEST_CASE("Session: symbols such as π stay in the history as typed (R1, step 13)") {
    TempDir dir;
    const fs::path file = dir.path() / "session.txt";
    {
        Session session = Session::open(file);
        CHECK(session.calculate("2π").input == "2π");
        CHECK(session.calculate("×2").input == "Ans×2");    // S7
        CHECK(session.calculate("√(16").input == "√(16)");  // S4
    }
    const std::vector<Entry> expected = {
        {"2π", 2 * std::numbers::pi}, {"Ans×2", 4 * std::numbers::pi}, {"√(16)", 4}};
    CHECK(Session::open(file).history() == expected);
}

TEST_CASE("Session: Ans keeps every bit of the result, also after a restart") {
    TempDir dir;
    const fs::path file = dir.path() / "session.txt";
    REQUIRE(Session::open(file).calculate("2/3").value == 2.0 / 3);
    Session restarted = Session::open(file);
    CHECK(restarted.ans() == 2.0 / 3);               // the file holds the exact result
    CHECK(restarted.calculate("Ans*3").value == 2);  // 0.6666666667*3 would not be 2
}

TEST_CASE("Session: while the file is damaged, Ans starts again from this run") {
    TempDir dir;
    const fs::path file = dir.path() / "session.txt";
    write_file(file, kDamaged);  // its good entry is 1+2*3 = 7
    Session session = Session::open(file);
    REQUIRE(session.damaged());
    CHECK(session.ans() == 0);  // history() is empty until :recover or :reset
    REQUIRE(session.calculate("4*4").value == 16);
    CHECK(session.ans() == 16);
    REQUIRE(session.recover().has_value());  // the history is now 1+2*3 = 7, then 4*4 = 16
    CHECK(session.ans() == 16);

    // With nothing calculated before :recover, Ans is the newest good entry of the file.
    TempDir other;
    write_file(other.path() / "session.txt", kDamaged);
    Session recovered = Session::open(other.path() / "session.txt");
    CHECK(recovered.ans() == 0);
    REQUIRE(recovered.recover().has_value());
    CHECK(recovered.ans() == 7);
}

TEST_CASE("Session: -> stores a variable, which later lines can use (S8, R11)") {
    TempDir dir;
    const fs::path file = dir.path() / "session.txt";
    {
        Session session = Session::open(file);
        CHECK(session.variables().empty());
        const Calculation stored = session.calculate("5->A");
        CHECK(stored.input == "5->A");
        CHECK(stored.value == 5);
        CHECK(session.variables() == Variables{{'A', 5}});
        CHECK(session.ans() == 5);  // a store is a calculation like any other
        CHECK(session.calculate("A^2").value == 25);
        CHECK(session.calculate("A+1->A").value == 6);  // the old value, then the new one
        CHECK(session.variables() == Variables{{'A', 6}});

        // An error changes nothing: no variable, no history, no Ans (U9.2).
        const std::vector<Entry> before = session.history();
        CHECK_FALSE(session.calculate("1/0->A").value.has_value());
        CHECK_FALSE(session.calculate("1/0->B").value.has_value());
        CHECK_FALSE(session.calculate("3->pi").value.has_value());
        CHECK_FALSE(session.calculate("C").value.has_value());
        CHECK(session.variables() == Variables{{'A', 6}});
        CHECK(session.history() == before);
        CHECK(session.ans() == 6);

        // A line that starts with -> stores Ans (S7, A1 of step 9).
        const Calculation from_ans = session.calculate("->b");
        CHECK(from_ans.input == "Ans->b");
        CHECK(from_ans.value == 6);
        CHECK(session.variables() == Variables{{'A', 6}, {'b', 6}});
        CHECK(session.history().back() == Entry{"Ans->b", 6});
    }
    // The variables are saved, and come back after a restart (U9.3).
    CHECK(contains_line(read_file(file), line("var\tA\t6")));
    Session restarted = Session::open(file);
    CHECK(restarted.variables() == Variables{{'A', 6}, {'b', 6}});
    CHECK(restarted.calculate("A*b").value == 36);
}

TEST_CASE("Session: >Frac changes only how the result is shown (step 11)") {
    TempDir dir;
    const fs::path file = dir.path() / "session.txt";
    {
        Session session = Session::open(file);
        const Calculation fraction = session.calculate("0.75>Frac");
        CHECK(fraction.input == "0.75>Frac");
        CHECK(fraction.value == 0.75);
        CHECK(fraction.as_fraction);
        CHECK_FALSE(session.calculate("1+1").as_fraction);
        // Ans is the number itself (U11.3).
        CHECK(session.calculate("0.75>Frac").value == 0.75);
        CHECK(session.ans() == 0.75);
        CHECK(session.calculate("Ans*4").value == 3);
        // A line that starts with > shows Ans as a fraction (S7).
        const Calculation from_ans = session.calculate(">Frac");
        CHECK(from_ans.input == "Ans>Frac");
        CHECK(from_ans.value == 3);
        CHECK(from_ans.as_fraction);
        // With -> as well, the variable gets the number.
        CHECK(session.calculate("1/3->A>Frac").as_fraction);
        CHECK(session.variables() == Variables{{'A', 1.0 / 3}});
        // An error is not a result at all.
        const Calculation error = session.calculate("1/0>Frac");
        CHECK_FALSE(error.value.has_value());
        CHECK_FALSE(error.as_fraction);
        // The history keeps the line, >Frac and all, and the number.
        CHECK(session.history().back() == Entry{"1/3->A>Frac", 1.0 / 3});
    }
    // So does the file, in the same format as before step 11.
    const std::string text = read_file(file);
    CHECK(contains_line(text, line("entry\t0.75\t0.75>Frac")));
    CHECK(contains_line(text, line("entry\t3\tAns>Frac")));
    CHECK(Session::open(file).ans() == 1.0 / 3);
}

TEST_CASE("Session: a variable keeps every bit of its value, also after a restart") {
    TempDir dir;
    const fs::path file = dir.path() / "session.txt";
    REQUIRE(Session::open(file).calculate("1/3->A").value == 1.0 / 3);
    Session restarted = Session::open(file);
    CHECK(restarted.variables().at('A') == 1.0 / 3);
    CHECK(restarted.calculate("A*3").value == 1);  // 0.3333333333*3 would not be 1
}

TEST_CASE("Session: while the file is damaged, its variables wait for :recover") {
    // A = 5 and B = 2, then an entry line with a wrong checksum.
    const std::string text = "calc-session 2\n" + line("var\tA\t5") + line("var\tB\t2") +
                             line("entry\t5\t5->A") + "entry\t2\t2->B\t00000000\n" + "end 4\n";
    TempDir dir;
    const fs::path file = dir.path() / "session.txt";
    write_file(file, text);
    Session session = Session::open(file);
    REQUIRE(session.damaged());
    CHECK(session.variables().empty());  // like the history: only this run's until :recover
    CHECK(session.recoverable_variable_count() == 2);
    CHECK_FALSE(session.calculate("A").value.has_value());
    REQUIRE(session.calculate("7->B").value == 7);
    REQUIRE(session.recover().has_value());
    // The file's variables, but B has this run's value.
    CHECK(session.variables() == Variables{{'A', 5}, {'B', 7}});
    CHECK(Session::open(file).variables() == session.variables());

    // :reset keeps only this run's variables.
    TempDir other;
    write_file(other.path() / "session.txt", text);
    Session reset = Session::open(other.path() / "session.txt");
    REQUIRE(reset.calculate("1->c").value == 1);
    REQUIRE(reset.reset().has_value());
    CHECK(reset.variables() == Variables{{'c', 1}});
    CHECK(Session::open(other.path() / "session.txt").variables() == Variables{{'c', 1}});
}

TEST_CASE(
    "Session file: a line for the window of graphs, if it is not the standard one (step 17)") {
    const Window window{-5, 5, -0.1, 1.0 / 3};
    const std::string text = to_text({}, AngleMode::Degrees, {}, window, {{'A', 7}}, {});
    // After the mode lines and before the variables, with every digit of its numbers.
    CHECK(text == "calc-session 2\n" + line("mode\tangle\tdeg") +
                      line("window\t-5\t5\t-0.1\t0.3333333333333333") + line("var\tA\t7") +
                      "end 3\n");
    const Parsed parsed = parse_text(text);
    CHECK_FALSE(parsed.problem.has_value());
    CHECK(parsed.window == window);
    // The example in session_file.hpp.
    CHECK(line("window\t-5\t5\t-3\t3") == "window\t-5\t5\t-3\t3\t6a65d833\n");
    // The standard window: no line, so the file is as before windows existed.
    CHECK(to_text({}, AngleMode::Radians, {}, Window{}, {}, {}) == "calc-session 2\nend 0\n");
    CHECK(parse_text(kTwoEntries).window == Window{});

    check_damage({
        {"calc-session 2\n" + line("window\t-5\t5\t-3") + "end 1\n",
         "line 2: a window must have four numbers", 0},
        {"calc-session 2\n" + line("window") + "end 1\n", "line 2: a window must have four numbers",
         0},
        {"calc-session 2\n" + line("window\t-5\t5\t-3\t3\t9") + "end 1\n",
         "line 2: a window must have four numbers", 0},
        {"calc-session 2\n" + line("window\t-5\t5\tx\t3") + "end 1\n",
         "line 2: a number of the window is not valid", 0},
        {"calc-session 2\n" + line("window\t5\t-5\t-3\t3") + "end 1\n",
         "line 2: the window is not valid: x must go from a smaller to a larger number", 0},
        {"calc-session 2\n" + line("window\t-5\t5\t-3\t3") + line("window\t-6\t6\t-3\t3") +
             "end 2\n",
         "line 3: the window is given twice", 0},
    });
    // Like a mode, a good window line counts even if the file is damaged elsewhere.
    const Parsed damaged = parse_text("calc-session 2\n" + line("window\t-5\t5\t-3\t3") +
                                      line("window\t-6\t6\t-3\t3") + "entry\t2\t1+1\t0\nend 3\n");
    CHECK(damaged.problem.has_value());
    CHECK(damaged.window == Window{-5, 5, -3, 3});
}

TEST_CASE("Session: the window is saved at once, and restored (step 17)") {
    TempDir dir;
    const fs::path file = dir.path() / "session.txt";
    const Window window{-5, 5, -3, 3};
    {
        Session session = Session::open(file);
        CHECK(session.window() == Window{});
        CHECK_FALSE(session.set_window(Window{}).has_value());
        CHECK_FALSE(fs::exists(file));  // nothing has changed, so nothing is saved
        CHECK_FALSE(session.set_window(window).has_value());
        CHECK_FALSE(session.window_unsaved());
        CHECK(contains_line(read_file(file), line("window\t-5\t5\t-3\t3")));

        Session second = Session::open(file);  // read-only: the first one holds the lock
        CHECK(second.window() == window);
        CHECK_FALSE(second.set_window(Window{}).has_value());
        CHECK(second.window_unsaved());
        CHECK_FALSE(second.set_window(window).has_value());
        CHECK_FALSE(second.window_unsaved());
    }
    {
        Session restarted = Session::open(file);
        CHECK(restarted.window() == window);
        CHECK_FALSE(restarted.set_window(Window{}).has_value());
        CHECK(read_file(file) == "calc-session 2\nend 0\n");
    }
    // A damaged file: its window is used at once, and :recover writes the one in use.
    write_file(file,
               "calc-session 2\n" + line("window\t-5\t5\t-3\t3") + "entry\t2\t1+1\t0\nend 2\n");
    Session damaged = Session::open(file);
    REQUIRE(damaged.damaged());
    CHECK(damaged.window() == window);
    REQUIRE(damaged.recover().has_value());
    CHECK(contains_line(read_file(file), line("window\t-5\t5\t-3\t3")));
}

TEST_CASE("Session: a table calculates with the same values as a line (step 16)") {
    TempDir dir;
    Session session = Session::open(dir.path() / "session.txt");
    CHECK(session.context().ans == 0);
    REQUIRE(session.calculate("5->A").value == 5);
    REQUIRE_FALSE(session.set_function('1', function("A*x")).has_value());
    REQUIRE_FALSE(session.set_angle_mode(AngleMode::Degrees).has_value());
    const calc::expr::Context context = session.context();
    CHECK(context.angle_mode == AngleMode::Degrees);
    CHECK(context.ans == 5);
    CHECK(context.variables == Variables{{'A', 5}});
    CHECK(texts(context.functions) == Texts{{'1', "A*x"}});
}

TEST_CASE("Session: functions are saved at once, and restored (step 15)") {
    TempDir dir;
    const fs::path file = dir.path() / "session.txt";
    {
        Session session = Session::open(file);
        CHECK(session.functions().empty());
        REQUIRE(session.calculate("3->A").value == 3);
        CHECK_FALSE(session.set_function('1', function("x^2-2")).has_value());
        CHECK(contains_line(read_file(file), line("func\t1\tx^2-2")));
        // Not a calculation: Ans and the history stay as they were.
        CHECK(session.ans() == 3);
        CHECK(session.history().size() == 1);
        CHECK(session.unsaved_functions().empty());

        CHECK(session.calculate("Y1(A)").value == 7);
        CHECK(session.history().back() == Entry{"Y1(A)", 7});
        CHECK_FALSE(session.set_function('1', function("x+A")).has_value());  // a new Y1
        CHECK(session.calculate("Y1(1)").value == 4);
        CHECK(session.calculate("10->A").value == 10);
        CHECK(session.calculate("Y1(1)").value == 11);       // A is read when Y1 is used
        CHECK(session.variables() == Variables{{'A', 10}});  // using a function changes no variable

        CHECK_FALSE(session.set_function('2', function("2Y1")).has_value());
        CHECK_FALSE(session.set_function('3', function("x")).has_value());
        CHECK_FALSE(session.delete_function('3').has_value());
        CHECK_FALSE(contains_line(read_file(file), line("func\t3\tx")));
    }
    Session restarted = Session::open(file);
    CHECK_FALSE(restarted.damaged());
    CHECK(texts(restarted.functions()) == Texts{{'1', "x+A"}, {'2', "2Y1"}});
    CHECK(restarted.unsaved_functions().empty());
    CHECK(restarted.calculate("Y2(1)").value == 22);
}

TEST_CASE("Session: functions that are not saved are known (step 15)") {
    TempDir dir;
    const fs::path file = dir.path() / "session.txt";
    Session first = Session::open(file);
    REQUIRE_FALSE(first.set_function('1', function("x")).has_value());
    REQUIRE_FALSE(first.set_function('2', function("2x")).has_value());
    Session second = Session::open(file);  // read-only: the first one holds the lock
    REQUIRE(second.read_only());
    const std::string before = read_file(file);
    CHECK_FALSE(second.set_function('0', function("x+1")).has_value());  // not even tried
    CHECK_FALSE(second.set_function('2', function("3x")).has_value());
    CHECK_FALSE(second.delete_function('1').has_value());
    CHECK(second.calculate("Y0(Y2(2))").value == 7);  // used in this run all the same
    CHECK(second.unsaved_functions() == std::vector<char>{'1', '2', '0'});
    CHECK(read_file(file) == before);
    // Back to what is in the file: nothing is unsaved any more.
    CHECK_FALSE(second.set_function('1', function("x")).has_value());
    CHECK_FALSE(second.set_function('2', function("2x")).has_value());
    CHECK_FALSE(second.delete_function('0').has_value());
    CHECK(second.unsaved_functions().empty());

    // A save that fails is reported.
    TempDir other;
    fs::create_directory(other.path() / "session.txt.tmp");  // the temporary file cannot be made
    Session failing = Session::open(other.path() / "session.txt");
    REQUIRE(failing.saving());
    const std::optional<std::string> error = failing.set_function('1', function("x"));
    REQUIRE(error.has_value());
    CHECK(error->starts_with("cannot create '"));
    CHECK(failing.unsaved_functions() == std::vector<char>{'1'});
}

TEST_CASE("Session: while the file is damaged, its functions wait for :recover (step 15)") {
    const std::string text = "calc-session 2\n" + line("func\t1\tx^2") + line("func\t2\t2x") +
                             "entry\t2\t1+1\t00000000\n" + "end 3\n";
    TempDir dir;
    const fs::path file = dir.path() / "session.txt";
    write_file(file, text);
    Session session = Session::open(file);
    REQUIRE(session.damaged());
    CHECK(session.functions().empty());
    CHECK(session.recoverable_function_count() == 2);
    CHECK_FALSE(session.calculate("Y1(2)").value.has_value());
    CHECK_FALSE(session.set_function('2', function("3x")).has_value());
    CHECK(read_file(file) == text);  // not changed
    CHECK(session.unsaved_functions() == std::vector<char>{'2'});
    REQUIRE(session.recover().has_value());
    // The file's functions, but Y2 is this run's.
    CHECK(texts(session.functions()) == Texts{{'1', "x^2"}, {'2', "3x"}});
    CHECK(session.recoverable_function_count() == 0);
    CHECK(session.unsaved_functions().empty());
    CHECK(texts(Session::open(file).functions()) == texts(session.functions()));

    // :reset keeps only this run's functions.
    TempDir other;
    write_file(other.path() / "session.txt", text);
    Session reset = Session::open(other.path() / "session.txt");
    REQUIRE_FALSE(reset.set_function('0', function("x")).has_value());
    REQUIRE(reset.reset().has_value());
    CHECK(texts(reset.functions()) == Texts{{'0', "x"}});
    CHECK(texts(Session::open(other.path() / "session.txt").functions()) == Texts{{'0', "x"}});
}

TEST_CASE("Session: a temporary file left over from a crash does not matter") {
    TempDir dir;
    const fs::path file = dir.path() / "session.txt";
    write_file(dir.path() / "session.txt.tmp", "left over");
    Session session = Session::open(file);
    REQUIRE(session.calculate("2+2").value == 4);
    CHECK(read_file(file) == "calc-session 2\nentry\t4\t2+2\t280eb38a\nend 1\n");
    CHECK_FALSE(fs::exists(dir.path() / "session.txt.tmp"));
}

TEST_CASE("FileLock: only one lock on a file at a time") {
    TempDir dir;
    const fs::path path = dir.path() / "x.lock";
    const fs::path other_path = dir.path() / "y.lock";
    {
        auto first = FileLock::acquire(path);
        REQUIRE(first.has_value());
        CHECK(fs::exists(path));
        const auto second = FileLock::acquire(path);
        REQUIRE_FALSE(second.has_value());
        CHECK(second.error().failure == FileLock::Failure::InUse);

        FileLock moved = std::move(*first);  // moving keeps the lock
        CHECK_FALSE(FileLock::acquire(path).has_value());

        auto other = FileLock::acquire(other_path);
        REQUIRE(other.has_value());
        moved = std::move(*other);  // releases x.lock, takes over y.lock
        CHECK(FileLock::acquire(path).has_value());
        CHECK_FALSE(FileLock::acquire(other_path).has_value());
    }
    CHECK(FileLock::acquire(other_path).has_value());  // released when destroyed
    CHECK(fs::exists(path));                           // the lock file itself stays
}

TEST_CASE("Session: a second session on the same file is read-only") {
    TempDir dir;
    const fs::path file = dir.path() / "session.txt";
    Session first = Session::open(file);
    REQUIRE(first.calculate("1+1").value == 2);

    Session second = Session::open(file);
    CHECK(second.read_only());
    CHECK_FALSE(second.saving());
    REQUIRE(second.lock_problem().has_value());
    CHECK(second.lock_problem()->failure == FileLock::Failure::InUse);
    CHECK(second.restored_count() == 1);  // it still reads the file

    const Calculation calculation = second.calculate("2+2");
    CHECK(calculation.value == 4);
    CHECK_FALSE(calculation.save_error.has_value());  // saving is not even tried
    CHECK(second.unsaved_count() == 1);
    CHECK(read_file(file) == "calc-session 2\nentry\t2\t1+1\t3c01a9c9\nend 1\n");
}

TEST_CASE("Session: two sessions on one file never lose a saved calculation silently") {
    // The two-window problem: A and B open the same file; B saves 2+2 and ends; then A saves
    // its own, older history, and 2+2 would disappear without a warning.
    TempDir dir;
    const fs::path file = dir.path() / "session.txt";
    Session a = Session::open(file);
    REQUIRE(a.calculate("1+1").value == 2);
    bool b_said_saved = false;
    {
        Session b = Session::open(file);
        const Calculation calculation = b.calculate("2+2");
        REQUIRE(calculation.value == 4);
        b_said_saved = b.saving() && !calculation.save_error;
    }
    REQUIRE(a.calculate("3+3").value == 6);
    const std::vector<Entry> history = Session::open(file).history();
    const bool kept = std::ranges::find(history, Entry{"2+2", 4}) != history.end();
    CHECK((kept || !b_said_saved));
    const std::vector<Entry> expected = {{"1+1", 2}, {"3+3", 6}};
    CHECK(history == expected);
}

TEST_CASE("Session: :recover and :reset need the lock") {
    TempDir dir;
    const fs::path file = dir.path() / "session.txt";
    write_file(file, kDamaged);
    Session writer = Session::open(file);
    Session reader = Session::open(file);
    REQUIRE(reader.read_only());
    CHECK(reader.damaged());
    CHECK_FALSE(reader.recover().has_value());
    CHECK_FALSE(reader.reset().has_value());
    CHECK(read_file(file) == kDamaged);
    CHECK_FALSE(fs::exists(dir.path() / "session.txt.damaged-1"));
    CHECK(writer.recover().has_value());  // the session with the lock can
}

TEST_CASE("Session: after the first session ends, the next one can save") {
    TempDir dir;
    const fs::path file = dir.path() / "session.txt";
    {
        Session first = Session::open(file);
        REQUIRE(first.calculate("1+1").value == 2);
        const Session second = Session::open(file);
        REQUIRE(second.read_only());
    }  // both end here, and the lock is released
    Session again = Session::open(file);
    CHECK_FALSE(again.read_only());
    REQUIRE(again.calculate("4+4").value == 8);
    CHECK(read_file(file) ==
          "calc-session 2\nentry\t2\t1+1\t3c01a9c9\nentry\t8\t4+4\t0010870c\nend 2\n");
}

TEST_CASE("Session: a lock file that cannot be created makes the session read-only") {
    TempDir dir;
    Session session = Session::open(dir.path() / "no-such-folder" / "session.txt");
    CHECK(session.read_only());
    REQUIRE(session.lock_problem().has_value());
    CHECK(session.lock_problem()->failure == FileLock::Failure::Error);
    CHECK(session.lock_problem()->message.starts_with("cannot open '"));
    CHECK(session.calculate("1+1").value == 2);
    CHECK(session.unsaved_count() == 1);
    CHECK_FALSE(fs::exists(dir.path() / "no-such-folder"));
}
