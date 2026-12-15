// Tests for line editing without a terminal (apps/cli/line_editor.hpp): turning bytes into
// keys, editing and the history, and what is drawn, checked on a model of a screen
// (screen.hpp). tests/line_editing_test.cpp runs the real calc in a pseudo-terminal.

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "calc/expr/lexer.hpp"
#include "line_editor.hpp"
#include "screen.hpp"

using calc::cli::Key;
using calc::cli::KeyDecoder;
using calc::cli::LineDisplay;
using calc::cli::LineEditor;
using calc::cli::LineReader;
using calc::testing::Screen;
using Outcome = LineEditor::Outcome;
using Status = LineReader::Status;

namespace {

// The bytes that terminals send for these keys.
const std::string kUp = "\x1b[A";
const std::string kDown = "\x1b[B";
const std::string kLeft = "\x1b[D";
const std::string kRight = "\x1b[C";
const std::string kHome = "\x1b[H";
const std::string kEnd = "\x1b[F";
const std::string kDelete = "\x1b[3~";
const std::string kBackspace = "\x7f";

Key key(Key::Kind kind) { return Key{kind, ""}; }
Key character(std::string_view text) { return Key{Key::Kind::Character, std::string(text)}; }

// The keys in `bytes`.
std::vector<Key> decode(std::string_view bytes) {
    KeyDecoder decoder;
    std::vector<Key> keys;
    for (const char byte : bytes) {
        if (const std::optional<Key> k = decoder.add(byte)) keys.push_back(*k);
    }
    return keys;
}

// Presses the keys in `bytes`. Returns what the last one did.
Outcome press(LineEditor& editor, std::string_view bytes) {
    Outcome outcome = Outcome::Editing;
    for (const Key& k : decode(bytes)) outcome = editor.press(k);
    return outcome;
}

// Types `line` on a new line and presses Enter.
void enter(LineEditor& editor, std::string_view line) {
    editor.new_line();
    press(editor, std::string(line) + "\r");
}

// Checks that the screen shows "> " and `text` (ASCII only) from row `top` down, wrapped at
// `columns`, with empty rows below, and the cursor before the character at byte `cursor`.
void check_drawn(const Screen& screen, int columns, int rows, int top, const std::string& text,
                 std::size_t cursor) {
    const std::string line = "> " + text;
    const auto width = static_cast<std::size_t>(columns);
    int r = top;
    for (std::size_t start = 0; start < line.size(); start += width, ++r) {
        std::string part = line.substr(start, width);
        part.erase(part.find_last_not_of(' ') + 1);  // Screen::row leaves out spaces at the end
        CHECK(screen.row(r) == part);
    }
    for (; r < rows; ++r) CHECK(screen.row(r).empty());
    const std::size_t position = 2 + cursor;
    CHECK(screen.cursor_row() == top + static_cast<int>(position / width));
    CHECK(screen.cursor_column() == static_cast<int>(position % width));
    CHECK(screen.errors().empty());
}

}  // namespace

// ---- Keys ----

TEST_CASE("Line editing: keys from the bytes a terminal sends") {
    CHECK(decode("a1+ ") ==
          std::vector{character("a"), character("1"), character("+"), character(" ")});
    CHECK(decode("\r\n") == std::vector(2, key(Key::Kind::Enter)));
    CHECK(decode("\x7f\x08") == std::vector(2, key(Key::Kind::Backspace)));
    CHECK(decode("\x01\x05\x03\x04\t") == std::vector{key(Key::Kind::Home), key(Key::Kind::End),
                                                      key(Key::Kind::CtrlC), key(Key::Kind::CtrlD),
                                                      key(Key::Kind::Tab)});
    // The arrow keys, in both forms that terminals send.
    const std::vector arrows{key(Key::Kind::Up), key(Key::Kind::Down), key(Key::Kind::Right),
                             key(Key::Kind::Left)};
    CHECK(decode("\x1b[A\x1b[B\x1b[C\x1b[D") == arrows);
    CHECK(decode("\x1bOA\x1bOB\x1bOC\x1bOD") == arrows);
    CHECK(decode("\x1b[H\x1bOH\x1b[1~\x1b[7~") == std::vector(4, key(Key::Kind::Home)));
    CHECK(decode("\x1b[F\x1bOF\x1b[4~\x1b[8~") == std::vector(4, key(Key::Kind::End)));
    CHECK(decode(kDelete) == std::vector{key(Key::Kind::Delete)});
}

TEST_CASE("Line editing: other keys and stray bytes are dropped") {
    CHECK(decode("\x1b[1;5D").empty());                                   // Ctrl-Left
    CHECK(decode("\x1b[2~\x1b[5~").empty());                              // Insert, Page Up
    CHECK(decode("\x1b[200~7\x1b[201~") == std::vector{character("7")});  // marks around a paste
    CHECK(decode(std::string{'\x1b', 'b', 'c'}) == std::vector{character("c")});  // Alt-b, then c
    CHECK(decode("\x1b\x1b[D") == std::vector{key(Key::Kind::Left)});  // Alt-Left, some terminals
    CHECK(decode("\x1b\r") == std::vector{key(Key::Kind::Enter)});     // Esc, then Enter
    // Ctrl-Z and other control keys.
    CHECK(decode(std::string{'\x1a', '\x00', '\x1f', 'x'}) == std::vector{character("x")});
    // A sequence longer than any key.
    CHECK(decode("\x1b[" + std::string(30, '1') + "Ax") == std::vector{character("x")});
}

TEST_CASE("Line editing: Esc on its own is dropped after the wait") {
    KeyDecoder decoder;
    CHECK_FALSE(decoder.add('\x1b').has_value());
    CHECK(decoder.waiting());
    decoder.give_up();  // nothing more came within 100 ms
    CHECK_FALSE(decoder.waiting());
    CHECK(decoder.add('x') == character("x"));
}

TEST_CASE("Line editing: UTF-8 characters arrive whole, and invalid bytes are dropped") {
    CHECK(decode("π中😀") == std::vector{character("π"), character("中"), character("😀")});
    const std::vector a{character("a")};
    CHECK(decode(std::string("\x80") + "a") == a);              // a continuation byte on its own
    CHECK(decode(std::string("\xe4\xb8") + "a") == a);          // a character cut short
    CHECK(decode(std::string("\xc0\xaf") + "a") == a);          // '/' in two bytes instead of one
    CHECK(decode(std::string("\xed\xa0\x80") + "a") == a);      // a UTF-16 surrogate
    CHECK(decode(std::string("\xf5\x80\x80\x80") + "a") == a);  // beyond U+10FFFF
    CHECK(decode(std::string("\xc2\x85") + "a") == a);          // the C1 control character U+0085
}

// ---- Characters ----

TEST_CASE("Line editing: characters are 0, 1 or 2 columns wide") {
    using calc::cli::char_width;
    CHECK(char_width(U'1') == 1);
    CHECK(char_width(U'π') == 1);
    CHECK(char_width(U'中') == 2);
    CHECK(char_width(U'（') == 2);  // a full-width parenthesis, from a Chinese input method
    CHECK(char_width(U'한') == 2);
    CHECK(char_width(U'😀') == 2);
    CHECK(char_width(U'\u0301') == 0);  // a combining accent
    CHECK(char_width(U'\u200b') == 0);  // the zero width space
}

TEST_CASE("Line editing: the cursor moves over whole characters") {
    // 1, +, π (2 bytes), +, e with a combining accent (1 + 2 bytes)
    const std::string text = "1+π+e\u0301";
    REQUIRE(text.size() == 8);
    std::vector<std::size_t> forward{0};
    while (forward.back() < text.size()) {
        forward.push_back(calc::cli::next_boundary(text, forward.back()));
    }
    CHECK(forward == std::vector<std::size_t>{0, 1, 2, 4, 5, 8});
    std::vector<std::size_t> backward{text.size()};
    while (backward.back() > 0) {
        backward.push_back(calc::cli::previous_boundary(text, backward.back()));
    }
    CHECK(backward == std::vector<std::size_t>{8, 5, 4, 2, 1, 0});
}

// ---- The line ----

TEST_CASE("Line editing: typing, moving and deleting") {
    LineEditor editor;
    press(editor, "1+2*3");
    CHECK(editor.text() == "1+2*3");
    CHECK(editor.cursor() == 5);
    press(editor, kLeft + kLeft + kLeft + kLeft);  // onto the +
    CHECK(editor.cursor() == 1);
    press(editor, kDelete + "-");
    CHECK(editor.text() == "1-2*3");
    CHECK(editor.cursor() == 2);
    press(editor, kBackspace);
    CHECK(editor.text() == "12*3");
    CHECK(editor.cursor() == 1);
    press(editor, kHome + kBackspace + kLeft);  // nothing to delete or move to before the start
    CHECK(editor.text() == "12*3");
    CHECK(editor.cursor() == 0);
    press(editor, kEnd + kDelete + kRight);  // nor after the end
    CHECK(editor.text() == "12*3");
    CHECK(editor.cursor() == 4);
    press(editor, "\x01");  // Ctrl-A
    CHECK(editor.cursor() == 0);
    press(editor, "\x05");  // Ctrl-E
    CHECK(editor.cursor() == 4);
    press(editor, "\t1");  // Tab types a space
    CHECK(editor.text() == "12*3 1");
}

TEST_CASE("Line editing: a symbol is moved over and deleted whole (U13.4)") {
    for (const calc::expr::Symbol& symbol : calc::expr::kSymbols) {
        const std::string text(symbol.text);
        CAPTURE(text);
        LineEditor editor;
        press(editor, "2" + text + "+1");
        press(editor, kLeft + kLeft);  // before the +
        CHECK(editor.cursor() == 1 + text.size());
        press(editor, kLeft);  // one key moves over the whole symbol
        CHECK(editor.cursor() == 1);
        press(editor, kRight + kBackspace);  // and one key deletes it
        CHECK(editor.text() == "2+1");
        CHECK(editor.cursor() == 1);
        press(editor, text + kLeft + kDelete);  // typed again, then deleted with Delete
        CHECK(editor.text() == "2+1");
        CHECK(editor.cursor() == 1);
    }
}

TEST_CASE("Line editing: the symbols × ÷ → ► typed on an empty line come after Ans (S7)") {
    for (const std::string symbol : {"×", "÷", "→", "►"}) {
        LineEditor editor;
        press(editor, symbol);
        CHECK(editor.text() == "Ans" + symbol);
        CHECK(editor.cursor() == editor.text().size());
    }
    LineEditor editor;
    press(editor, "−2");  // the minus sign starts a negative number, as - does (S2)
    CHECK(editor.text() == "−2");
}

TEST_CASE("Line editing: an operator typed on an empty line comes after Ans (S7)") {
    LineEditor editor;
    press(editor, "*");
    CHECK(editor.text() == "Ans*");
    CHECK(editor.cursor() == 4);
    press(editor, "2");
    CHECK(editor.text() == "Ans*2");
    for (const std::string op : {"+", "/", "^"}) {
        editor.new_line();
        press(editor, op);
        CHECK(editor.text() == "Ans" + op);
    }
    // A minus sign starts a negative number (S2), and an operator later in the line is
    // only itself.
    editor.new_line();
    press(editor, "-2*");
    CHECK(editor.text() == "-2*");
    // Once everything is deleted, the line is empty again.
    press(editor, kBackspace + kBackspace + kBackspace + "+");
    CHECK(editor.text() == "Ans+");
    // A line with a space or another character in it is not empty, even with the cursor at
    // its start. (calc still puts Ans in front when it calculates " *2" or "*2".)
    editor.new_line();
    press(editor, " *");
    CHECK(editor.text() == " *");
    editor.new_line();
    press(editor, "2" + kHome + "*");
    CHECK(editor.text() == "*2");
    // Enter gives the line as it is shown, and Up brings it back the same way.
    editor.new_line();
    CHECK(press(editor, "/4\r") == Outcome::Done);
    CHECK(editor.line().text == "Ans/4");
    editor.new_line();
    press(editor, kUp);
    CHECK(editor.text() == "Ans/4");
    press(editor, "*");  // not an empty line: the * goes at the cursor, at the end
    CHECK(editor.text() == "Ans/4*");
}

TEST_CASE("Line editing: -> typed on an empty line comes after Ans (step 9)") {
    LineEditor editor;
    press(editor, "-");
    CHECK(editor.text() == "-");  // it may still start a negative number (S2)
    press(editor, ">");
    CHECK(editor.text() == "Ans->");
    CHECK(editor.cursor() == 5);
    press(editor, "A");
    CHECK(editor.text() == "Ans->A");
    // Only right after a - that is alone on the line, with the cursor after it.
    for (const std::string& keys :
         std::vector<std::string>{"-2->A", "--", " ->", "-" + kHome + ">"}) {
        editor.new_line();
        press(editor, keys);
        CHECK(editor.text().find("Ans") == std::string::npos);
    }
    CHECK(editor.text() == ">-");  // the last one: > went before the -
    // Once everything else is deleted, it works again.
    editor.new_line();
    press(editor, "-2" + kBackspace + ">");
    CHECK(editor.text() == "Ans->");
    // Enter gives the line as it is shown.
    CHECK(press(editor, "B\r") == Outcome::Done);
    CHECK(editor.line().text == "Ans->B");
}

TEST_CASE("Line editing: > typed on an empty line comes after Ans (step 11)") {
    LineEditor editor;
    press(editor, ">");
    CHECK(editor.text() == "Ans>");
    CHECK(editor.cursor() == 4);
    press(editor, "Frac");
    CHECK(editor.text() == "Ans>Frac");
    CHECK(press(editor, "\r") == Outcome::Done);
    CHECK(editor.line().text == "Ans>Frac");
    // Later in the line, > is only itself.
    editor.new_line();
    press(editor, "0.75>Frac");
    CHECK(editor.text() == "0.75>Frac");
}

TEST_CASE("Line editing: moving and deleting never split a character") {
    LineEditor editor;
    press(editor, "2*π（");  // 2, *, π (2 bytes), （ (3 bytes)
    press(editor, kLeft);
    CHECK(editor.cursor() == 4);
    press(editor, kBackspace);
    CHECK(editor.text() == "2*（");
    CHECK(editor.cursor() == 2);
    press(editor, kDelete);
    CHECK(editor.text() == "2*");
}

TEST_CASE("Line editing: Enter, Ctrl-C and Ctrl-D") {
    LineEditor editor;
    CHECK(press(editor, "1+1\r") == Outcome::Done);
    CHECK(editor.line().text == "1+1");
    CHECK(editor.line().length == 3);
    editor.new_line();
    CHECK(press(editor, "12\x03") == Outcome::Cancelled);
    editor.new_line();
    CHECK(press(editor, "\x04") == Outcome::EndOfInput);  // on an empty line
    press(editor, "12" + kLeft);
    CHECK(press(editor, "\x04") == Outcome::Editing);  // on a line with text: like Delete
    CHECK(editor.text() == "1");
}

TEST_CASE("Line editing: Up and Down go through the earlier lines") {
    LineEditor editor({"1+2*3", "(1+2)*3"});  // restored from the session file
    press(editor, kUp);
    CHECK(editor.text() == "(1+2)*3");
    CHECK(editor.cursor() == 7);  // at the end of the line
    press(editor, kUp);
    CHECK(editor.text() == "1+2*3");
    press(editor, kUp);  // there is nothing older
    CHECK(editor.text() == "1+2*3");
    press(editor, kDown);
    CHECK(editor.text() == "(1+2)*3");
    press(editor, kDown);  // back to the new line
    CHECK(editor.text().empty());
    press(editor, kDown);
    CHECK(editor.text().empty());

    // Every line typed is added, errors and commands too, but not a blank line, a line
    // dropped with Ctrl-C, or the same line twice in a row.
    enter(editor, "2*(3+4");
    enter(editor, "2*(3+4");
    enter(editor, ":history");
    enter(editor, "   ");
    editor.new_line();
    press(editor, "5\x03");
    CHECK(editor.history() == std::vector<std::string>{"1+2*3", "(1+2)*3", "2*(3+4", ":history"});
}

TEST_CASE("Line editing: changes to an earlier line last until Enter; the history stays") {
    LineEditor editor({"1+1", "2+2"});
    press(editor, "3*");              // the new line
    press(editor, kUp + "0");         // 2+20
    press(editor, kUp + kBackspace);  // 1+
    press(editor, kDown);
    CHECK(editor.text() == "2+20");
    press(editor, kDown);
    CHECK(editor.text() == "3*");
    press(editor, kUp + kUp);
    CHECK(editor.text() == "1+");
    CHECK(press(editor, "5\r") == Outcome::Done);
    CHECK(editor.line().text == "1+5");
    CHECK(editor.history() == std::vector<std::string>{"1+1", "2+2", "1+5"});
    editor.new_line();
    press(editor, kUp + kUp);  // the changes went with the line
    CHECK(editor.text() == "2+2");
}

TEST_CASE("Line editing: at most 1000 earlier lines") {
    std::vector<std::string> lines;
    for (int i = 0; i < 1005; ++i) lines.push_back(std::to_string(i));
    LineEditor editor(lines);
    CHECK(editor.history().size() == 1000);
    CHECK(editor.history().front() == "5");
    enter(editor, "x");
    CHECK(editor.history().size() == 1000);
    CHECK(editor.history().front() == "6");
    CHECK(editor.history().back() == "x");
}

TEST_CASE("Line editing: a full line refuses characters, which still count") {
    LineEditor editor({"7"}, 10);  // at most 10 bytes
    press(editor, "1234567890");
    CHECK_FALSE(editor.take_bell());
    press(editor, "12");
    CHECK(editor.text() == "1234567890");
    CHECK(editor.take_bell());
    CHECK_FALSE(editor.take_bell());  // once
    CHECK(editor.line().length == 12);
    press(editor, kUp + kDown);  // to an earlier line and back
    CHECK(editor.line().length == 12);
    press(editor, kBackspace);  // the refused characters do not come back
    CHECK(editor.line().length == 11);
    press(editor, "π");  // 2 bytes do not fit in the 1 byte left
    CHECK(editor.text() == "123456789");
    CHECK(editor.line().length == 13);
    CHECK(press(editor, "\r") == Outcome::Done);
    CHECK(editor.history() == std::vector<std::string>{"7"});  // too long: not added
}

// ---- The screen ----

TEST_CASE("Line editing: the line is drawn after the prompt, the cursor in its place") {
    Screen screen(20, 5);
    LineDisplay display("> ");
    screen.write(display.draw("1+2", 3, 20));
    check_drawn(screen, 20, 5, 0, "1+2", 3);
    screen.write(display.draw("1+2", 1, 20));
    check_drawn(screen, 20, 5, 0, "1+2", 1);
    screen.write(display.draw("1", 1, 20));  // the rest of the old line is erased
    check_drawn(screen, 20, 5, 0, "1", 1);
}

TEST_CASE("Line editing: a line wider than the window wraps, and the cursor stays right") {
    constexpr int kColumns = 10;
    constexpr int kRows = 8;
    Screen screen(kColumns, kRows);
    LineDisplay display("> ");
    std::string text;
    // Type 30 characters, which take 4 rows. The prompt and 8 characters fill the first row
    // exactly, and the cursor goes to the start of the second.
    for (int i = 0; i < 30; ++i) {
        text += static_cast<char>('a' + i % 26);
        screen.write(display.draw(text, text.size(), kColumns));
        INFO("typed " << text);
        check_drawn(screen, kColumns, kRows, 0, text, text.size());
    }
    // Move to the start, one character at a time.
    for (std::size_t cursor = text.size(); cursor-- > 0;) {
        screen.write(display.draw(text, cursor, kColumns));
        INFO("cursor at " << cursor);
        check_drawn(screen, kColumns, kRows, 0, text, cursor);
    }
    // Delete from the middle until the line is empty: rows no longer used are erased.
    std::size_t cursor = 15;
    while (!text.empty()) {
        cursor = std::min(cursor, text.size());
        if (cursor > 0) --cursor;
        text.erase(cursor, 1);
        screen.write(display.draw(text, cursor, kColumns));
        INFO("deleted down to " << text);
        check_drawn(screen, kColumns, kRows, 0, text, cursor);
    }
}

TEST_CASE("Line editing: a 2-column character that does not fit goes to the next row") {
    Screen screen(10, 4);
    LineDisplay display("> ");
    const std::string text = "1234567中文";  // "> 1234567" takes 9 columns; 中 needs 2
    screen.write(display.draw(text, text.size(), 10));
    CHECK(screen.row(0) == "> 1234567");
    CHECK(screen.row(1) == "中文");
    CHECK(screen.cursor_row() == 1);
    CHECK(screen.cursor_column() == 4);
    screen.write(display.draw(text, 7, 10));  // before 中
    CHECK(screen.cursor_row() == 1);
    CHECK(screen.cursor_column() == 0);
    screen.write(display.draw(text, 6, 10));  // before 7
    CHECK(screen.cursor_row() == 0);
    CHECK(screen.cursor_column() == 8);
    const std::string full = "12345678中文文文文";  // fills two rows exactly
    screen.write(display.draw(full, full.size(), 10));
    CHECK(screen.row(0) == "> 12345678");
    CHECK(screen.row(1) == "中文文文文");
    CHECK(screen.cursor_row() == 2);
    CHECK(screen.cursor_column() == 0);
    CHECK(screen.errors().empty());
}

TEST_CASE("Line editing: drawing again works after the line made the screen scroll") {
    Screen screen(10, 3);
    screen.write("a\r\nb\r\n");  // earlier output: the prompt starts on the last row
    LineDisplay display("> ");
    const std::string text(20, '1');  // 22 columns with the prompt: 3 rows
    screen.write(display.draw(text, text.size(), 10));
    CHECK(screen.row(0) == "> 11111111");  // a and b scrolled off the top
    CHECK(screen.row(1) == "1111111111");
    CHECK(screen.row(2) == "11");
    screen.write(display.draw(text, 0, 10));
    CHECK(screen.cursor_row() == 0);
    CHECK(screen.cursor_column() == 2);
    screen.write(display.draw("1", 1, 10));
    check_drawn(screen, 10, 3, 0, "1", 1);
}

TEST_CASE("Line editing: a finished line stays, and the output goes on below it") {
    Screen screen(10, 5);
    LineDisplay display("> ");
    screen.write(display.draw("12", 0, 10));
    screen.write(display.finish("12", 10));
    CHECK(screen.row(0) == "> 12");
    CHECK(screen.cursor_row() == 1);
    CHECK(screen.cursor_column() == 0);
    // A line that fills its row exactly: no empty row after it.
    screen.write(display.draw("12345678", 8, 10));
    screen.write(display.finish("12345678", 10));
    CHECK(screen.row(1) == "> 12345678");
    CHECK(screen.cursor_row() == 2);
    CHECK(screen.cursor_column() == 0);
    // Ctrl-C writes ^C after the line.
    screen.write(display.draw("9", 0, 10));
    screen.write(display.finish("9", 10, "^C"));
    CHECK(screen.row(2) == "> 9^C");
    CHECK(screen.cursor_row() == 3);
    CHECK(screen.cursor_column() == 0);
    CHECK(screen.errors().empty());
}

// ---- Lines from bytes ----

TEST_CASE("Line editing: a paste of several lines gives one line at a time") {
    Screen screen(40, 10);
    LineReader reader("> ", {});
    screen.write(reader.start(40));
    LineReader::Result result = reader.feed("1+1\n2+2\n3", 40);
    screen.write(result.output);
    CHECK(result.status == Status::Done);
    CHECK(result.line.text == "1+1");
    screen.write("= 2\r\n");  // what calc prints
    screen.write(reader.start(40));
    result = reader.feed("", 40);  // the rest of the paste
    screen.write(result.output);
    CHECK(result.status == Status::Done);
    CHECK(result.line.text == "2+2");
    screen.write("= 4\r\n");
    screen.write(reader.start(40));
    result = reader.feed("", 40);
    screen.write(result.output);
    CHECK(result.status == Status::Editing);
    CHECK(screen.row(0) == "> 1+1");
    CHECK(screen.row(1) == "= 2");
    CHECK(screen.row(2) == "> 2+2");
    CHECK(screen.row(3) == "= 4");
    CHECK(screen.row(4) == "> 3");
    CHECK(screen.cursor_row() == 4);
    CHECK(screen.cursor_column() == 3);
}

TEST_CASE("Line editing: Ctrl-C drops the line and starts a new one") {
    Screen screen(40, 10);
    LineReader reader("> ", {});
    screen.write(reader.start(40));
    const LineReader::Result result = reader.feed(std::string("12345\x03") + "6*7\r", 40);
    screen.write(result.output);
    CHECK(result.status == Status::Done);
    CHECK(result.line.text == "6*7");
    CHECK(screen.row(0) == "> 12345^C");
    CHECK(screen.row(1) == "> 6*7");
    CHECK(screen.cursor_row() == 2);
    CHECK(reader.editor().history() == std::vector<std::string>{"6*7"});
}

TEST_CASE("Line editing: Ctrl-D on an empty line ends the input") {
    Screen screen(40, 10);
    LineReader reader("> ", {});
    screen.write(reader.start(40));
    const LineReader::Result result = reader.feed("\x04", 40);
    screen.write(result.output);
    CHECK(result.status == Status::EndOfInput);
    CHECK(screen.row(0) == ">");
    CHECK(screen.cursor_row() == 1);
    CHECK(screen.cursor_column() == 0);
}

TEST_CASE("Line editing: a line over the limit beeps once and keeps its full length") {
    Screen screen(80, 24);
    LineReader reader("> ", {});
    screen.write(reader.start(80));
    LineReader::Result result = reader.feed(std::string(1005, '1'), 80);
    screen.write(result.output);
    CHECK(screen.bells() == 1);
    result = reader.feed("\r", 80);
    CHECK(result.status == Status::Done);
    CHECK(result.line.text == std::string(1000, '1'));
    CHECK(result.line.length == 1005);  // the REPL reports 1005 characters as too long
}

TEST_CASE("Line editing: U4.5 without a terminal: delete +1 from the middle of a long line") {
    constexpr int kColumns = 80;
    constexpr int kRows = 24;
    Screen screen(kColumns, kRows);
    LineReader reader("> ", {});
    screen.write(reader.start(kColumns));
    const auto type = [&](std::string_view bytes) {
        const LineReader::Result result = reader.feed(bytes, kColumns);
        CHECK(result.output.find("\x1b[0") == std::string::npos);  // never a move by 0
        screen.write(result.output);
        return result;
    };
    std::string text;  // 1+1+...+1: 61 ones, 121 characters, wider than the window
    for (int i = 0; i < 121; ++i) {
        const std::string c = i % 2 == 0 ? "1" : "+";
        type(c);
        text += c;
        INFO("typed " << text.size() << " characters");
        check_drawn(screen, kColumns, kRows, 0, text, text.size());
    }
    for (std::size_t cursor = text.size(); cursor > 61;) {  // Left 60 times
        type(kLeft);
        --cursor;
        INFO("cursor at " << cursor);
        check_drawn(screen, kColumns, kRows, 0, text, cursor);
    }
    type(kBackspace);
    type(kBackspace);
    text.erase(59, 2);  // the 1 before the cursor and the + before it
    check_drawn(screen, kColumns, kRows, 0, text, 59);
    const LineReader::Result result = type("\r");
    CHECK(result.status == Status::Done);
    CHECK(result.line.text == text);
    CHECK(std::ranges::count(text, '1') == 60);
}
