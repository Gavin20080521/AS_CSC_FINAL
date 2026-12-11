#pragma once

// Line editing for a terminal, without the terminal itself (docs/04-first-loop.md, section
// 3.8). Everything here turns bytes and keys into strings, so tests can check it with no
// terminal at all:
//
//   bytes read from the terminal -> KeyDecoder -> keys -> LineEditor -> the line and cursor
//   bytes written to the terminal <- LineDisplay <-------------------------'
//
// LineReader puts the three together. terminal.hpp reads and writes the real terminal.

#include <cstddef>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "calc/expr/limits.hpp"
#include "repl.hpp"

namespace calc::cli {

// The most earlier lines that Up can bring back (docs/01-requirements.md, section 3.6).
inline constexpr std::size_t kMaxRecalledLines = 1000;

// ---- Characters ----

// How many bytes a UTF-8 character has, from its first byte: 1 to 4, or 0 if the byte cannot
// start a character.
std::size_t utf8_length(unsigned char first_byte);

struct Utf8Char {
    char32_t code_point = 0;
    std::size_t length = 0;  // in bytes
};

// The character that starts at text[i]. Bytes that are not valid UTF-8 give U+FFFD and
// length 1.
Utf8Char decode_utf8(std::string_view text, std::size_t i);

// How many columns a terminal uses for the character: 0 for a mark that combines with the
// character before it, 2 for Chinese, Japanese and Korean characters, full-width forms such
// as the full-width parenthesis U+FF08 and most emoji, 1 for the rest. A short table, not all
// of Unicode, and terminals do not all agree (docs/04-first-loop.md, section 6).
int char_width(char32_t c);

// Where the cursor goes from byte `i` when it moves right or left: past one character and the
// zero-width marks after it, so that a character is never split.
std::size_t next_boundary(std::string_view text, std::size_t i);
std::size_t previous_boundary(std::string_view text, std::size_t i);

// ---- Keys ----

struct Key {
    enum class Kind {
        Character,  // a character typed; `text` holds it in UTF-8
        Enter,
        Left,
        Right,
        Home,  // also Ctrl-A
        End,   // also Ctrl-E
        Up,
        Down,
        Backspace,
        Delete,
        Tab,
        CtrlC,
        CtrlD,
    };
    Kind kind = Kind::Character;
    std::string text;

    bool operator==(const Key&) const = default;
};

// Turns the bytes that a terminal sends into keys, one byte at a time. A key such as Left
// arrives as several bytes (ESC [ D), and so does a character such as π (two bytes in UTF-8).
// Bytes that are not a known key or a valid character are dropped.
class KeyDecoder {
  public:
    // Takes the next byte. Returns the key if this byte completes one.
    std::optional<Key> add(char byte);

    // True in the middle of a key, for example after ESC: the start of a longer sequence, or
    // the Esc key on its own. The terminal layer then waits at most 100 ms for the next byte.
    bool waiting() const { return state_ != State::Ground; }

    // No byte came in that time: drops the unfinished key. (Esc on its own does nothing.)
    void give_up();

  private:
    enum class State { Ground, Escape, Csi, Ss3, Utf8 };
    std::optional<Key> ground(unsigned char byte);

    State state_ = State::Ground;
    std::string pending_;     // Csi: the parameters so far, such as "3"; Utf8: the bytes so far
    bool too_long_ = false;   // Csi: longer than any known key; dropped at its last byte
    std::size_t length_ = 0;  // Utf8: how many bytes the character has
};

// ---- The line ----

// The line being typed, the cursor, and the earlier lines that Up and Down bring back
// (docs/01-requirements.md, section 3.8).
class LineEditor {
  public:
    // What a key did.
    enum class Outcome {
        Editing,     // the line is still being typed
        Done,        // Enter: line() is the line typed
        Cancelled,   // Ctrl-C: the line is dropped
        EndOfInput,  // Ctrl-D on an empty line
    };

    // `history`: earlier lines, oldest first, such as the expressions restored from the
    // session file. A line holds at most `limit` bytes.
    explicit LineEditor(std::vector<std::string> history = {},
                        std::size_t limit = expr::kMaxInputLength);

    // Acts on one key. A character goes in at the cursor, but an operator (+ * / ^) typed
    // on an empty line comes after "Ans" (S7), as on a TI-84: * gives "Ans*". So does the
    // store arrow: > typed after a - that is alone on the line gives "Ans->".
    Outcome press(const Key& key);

    // Starts the next line: empty, and Up starts again from the newest earlier line.
    void new_line();

    const std::string& text() const { return text_; }
    std::size_t cursor() const { return cursor_; }  // a byte index into text()

    // The line, with its full length: characters refused because the line was full count
    // too, so that Enter reports the line as too long (InputLine, repl.hpp).
    InputLine line() const { return {text_, text_.size() + refused_}; }

    const std::vector<std::string>& history() const { return history_; }

    // True once after a character was refused because the line was full: time to beep.
    bool take_bell();

  private:
    void insert(std::string_view character);
    void erase(std::size_t begin, std::size_t end);
    void recall(std::size_t index);
    void remember_line();

    struct Draft {
        std::string text;
        std::size_t refused = 0;
    };

    std::size_t limit_;
    std::string text_;
    std::size_t cursor_ = 0;
    std::size_t refused_ = 0;  // bytes typed while the line was full
    bool bell_ = false;
    std::vector<std::string> history_;  // oldest first; never changed by editing
    // Which line is shown: history_[index_], or the new line when index_ == history_.size().
    std::size_t index_ = 0;
    // Lines shown since this line started, as they were left, by index: changes to an earlier
    // line are kept until Enter or Ctrl-C, but the history itself does not change.
    std::map<std::size_t, Draft> drafts_;
};

// ---- The screen ----

// Draws the prompt and the line, and puts the cursor in its place. A line wider than the
// window goes on over the rows below, as the terminal wraps it. The display remembers the row
// it left the cursor on, so the next draw can go back to the prompt and draw over the old line.
class LineDisplay {
  public:
    explicit LineDisplay(std::string prompt) : prompt_(std::move(prompt)) {}

    // The bytes that draw the prompt and `text` over what was drawn before, and put the cursor
    // before the character at byte `cursor`. `columns`: how wide the window is.
    std::string draw(std::string_view text, std::size_t cursor, int columns);

    // The bytes that draw the line one last time with the cursor after its end, write `mark`
    // after it (such as "^C"), and move to the start of the next row. The next draw starts a
    // new line there.
    std::string finish(std::string_view text, int columns, std::string_view mark = {});

  private:
    std::string prompt_;
    int cursor_row_ = 0;     // rows from the prompt down to the cursor
    int cursor_column_ = 0;  // the cursor's column
};

// Reads lines from the bytes a terminal sends: KeyDecoder, LineEditor and LineDisplay
// together. It only turns bytes into bytes; TerminalLines (terminal.hpp) does the reading and
// writing.
class LineReader {
  public:
    LineReader(std::string prompt, std::vector<std::string> history)
        : editor_(std::move(history)), display_(std::move(prompt)) {}

    enum class Status { Editing, Done, EndOfInput };
    struct Result {
        std::string output;  // the bytes to write to the terminal
        Status status = Status::Editing;
        InputLine line;  // when status is Done: the line
    };

    // Starts a new line. Returns the bytes that draw the prompt.
    std::string start(int columns);

    // Handles bytes read from the terminal. If a line ends among them (a paste of several
    // lines), the bytes after it are kept: after the next start(), call feed with no bytes.
    Result feed(std::string_view bytes, int columns);

    bool waiting() const { return decoder_.waiting(); }
    void give_up() { decoder_.give_up(); }

    const LineEditor& editor() const { return editor_; }

  private:
    KeyDecoder decoder_;
    LineEditor editor_;
    LineDisplay display_;
    std::string unread_;  // bytes after the end of the last line, not handled yet
};

}  // namespace calc::cli
