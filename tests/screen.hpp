#pragma once

// A small model of a terminal screen, for tests of what calc draws (docs/04-first-loop.md,
// section 5). It handles what calc and its line editor write, the way xterm and most other
// terminals do:
//   - text in UTF-8, each character 0, 1 or 2 columns wide (calc::cli::char_width). After a
//     character in the last column the cursor stays there, and the next character goes to
//     the start of the next row. A 2-column character that does not fit goes to the next row.
//   - \r (to the start of the row), \n (down a row; at the bottom, the screen scrolls up),
//     \b (left a column), \a (a beep, counted).
//   - ESC [ n A, B, C, D (the cursor up, down, right, left n times; no n or 0 means once),
//     ESC [ J (erase from the cursor to the end of the screen), ESC [ K (to the end of the row).
// Anything else goes into errors(), so a test notices output it did not expect.

#include <algorithm>
#include <cstddef>
#include <format>
#include <string>
#include <string_view>
#include <vector>

#include "calc/expr/utf8.hpp"
#include "line_editor.hpp"

namespace calc::testing {

class Screen {
  public:
    Screen(int columns, int rows) : columns_(columns), rows_(rows) {
        for (int r = 0; r < rows; ++r) cells_.emplace_back(index(columns));
    }

    // Takes bytes written to the terminal. A character or sequence cut off at the end is
    // completed by the next call.
    void write(std::string_view bytes) {
        unread_ += bytes;
        std::size_t done = 0;
        while (done < unread_.size()) {
            const std::size_t used = step(std::string_view(unread_).substr(done));
            if (used == 0) break;  // the rest is incomplete
            done += used;
        }
        unread_.erase(0, done);
    }

    // The text on row r (0 is the top row), without spaces at the end.
    std::string row(int r) const {
        std::string text;
        for (const Cell& cell : cells_[index(r)]) {
            if (cell.wide_tail) continue;
            text += cell.text.empty() ? std::string(" ") : cell.text;
        }
        text.erase(text.find_last_not_of(' ') + 1);
        return text;
    }

    int cursor_row() const { return row_; }
    int cursor_column() const { return column_; }

    // Whether a row shows `text`.
    bool contains(std::string_view text) const {
        for (int r = 0; r < rows_; ++r) {
            if (row(r).find(text) != std::string::npos) return true;
        }
        return false;
    }

    int bells() const { return bells_; }
    const std::vector<std::string>& errors() const { return errors_; }

    // All rows and the cursor, for the message when a check fails.
    std::string dump() const {
        std::string text;
        for (int r = 0; r < rows_; ++r) text += std::format("{:2}|{}\n", r, row(r));
        text += std::format("cursor: row {}, column {}\n", row_, column_);
        for (const std::string& error : errors_) text += std::format("unexpected: {}\n", error);
        return text;
    }

  private:
    struct Cell {
        std::string text;        // the character and any marks on it; empty for a blank cell
        bool wide_tail = false;  // the right half of a 2-column character
    };
    using Row = std::vector<Cell>;

    static std::size_t index(int i) { return static_cast<std::size_t>(i); }
    Cell& cell(int r, int c) { return cells_[index(r)][index(c)]; }

    // Handles the character or control sequence at the start of `s`. Returns how many bytes
    // it used, or 0 if `s` ends in the middle of it.
    std::size_t step(std::string_view s) {
        const auto first = static_cast<unsigned char>(s[0]);
        switch (first) {
            case 0x1B:
                return escape(s);
            case '\r':
                column_ = 0;
                wrap_next_ = false;
                return 1;
            case '\n':
                line_feed();
                wrap_next_ = false;
                return 1;
            case '\b':
                column_ = std::max(column_ - 1, 0);
                wrap_next_ = false;
                return 1;
            case '\a':
                ++bells_;
                return 1;
            default:
                break;
        }
        const std::size_t length = expr::utf8_length(first);
        if (first < 0x20 || first == 0x7F || length == 0) {
            error(s.substr(0, 1));
            return 1;
        }
        if (s.size() < length) return 0;
        const expr::Utf8Char c = expr::decode_utf8(s, 0);
        if (c.length != length) {
            error(s.substr(0, 1));
            return 1;
        }
        put(s.substr(0, length), cli::char_width(c.code_point));
        return length;
    }

    // ESC [ <number> <letter>
    std::size_t escape(std::string_view s) {
        if (s.size() < 2) return 0;
        if (s[1] != '[') {
            error(s.substr(0, 2));
            return 2;
        }
        std::size_t end = 2;
        while (end < s.size() && s[end] >= 0x20 && s[end] <= 0x3F) ++end;
        if (end == s.size()) return 0;
        const std::size_t length = end + 1;
        int number = 0;
        for (const char digit : s.substr(2, end - 2)) {
            if (digit < '0' || digit > '9') {
                error(s.substr(0, length));
                return length;
            }
            number = number * 10 + (digit - '0');
        }
        const int count = std::max(number, 1);
        switch (s[end]) {
            case 'A':
                move_to(row_ - count, column_);
                break;
            case 'B':
                move_to(row_ + count, column_);
                break;
            case 'C':
                move_to(row_, column_ + count);
                break;
            case 'D':
                move_to(row_, column_ - count);
                break;
            case 'J':
                if (number != 0) error(s.substr(0, length));
                erase_to_end_of_row();
                for (int r = row_ + 1; r < rows_; ++r) cells_[index(r)] = Row(index(columns_));
                break;
            case 'K':
                if (number != 0) error(s.substr(0, length));
                erase_to_end_of_row();
                break;
            default:
                error(s.substr(0, length));
        }
        return length;
    }

    void move_to(int r, int c) {
        row_ = std::clamp(r, 0, rows_ - 1);
        column_ = std::clamp(c, 0, columns_ - 1);
        wrap_next_ = false;
    }

    void put(std::string_view text, int width) {
        if (width == 0) {  // a mark on the character before the cursor
            int c = wrap_next_ ? column_ : column_ - 1;
            if (c > 0 && cell(row_, c).wide_tail) --c;
            if (c >= 0) cell(row_, c).text += text;
            return;
        }
        if (wrap_next_ || column_ + width > columns_) {
            column_ = 0;
            line_feed();
            wrap_next_ = false;
        }
        clear(row_, column_);
        if (width == 2) clear(row_, column_ + 1);
        cell(row_, column_).text = std::string(text);
        if (width == 2) cell(row_, column_ + 1).wide_tail = true;
        column_ += width;
        if (column_ >= columns_) {  // the last column: wait there for the next character
            column_ = columns_ - 1;
            wrap_next_ = true;
        }
    }

    // Empties a cell, and the other half of a 2-column character on it.
    void clear(int r, int c) {
        if (cell(r, c).wide_tail && c > 0) cell(r, c - 1) = Cell{};
        if (c + 1 < columns_ && cell(r, c + 1).wide_tail) cell(r, c + 1) = Cell{};
        cell(r, c) = Cell{};
    }

    void erase_to_end_of_row() {
        for (int c = column_; c < columns_; ++c) clear(row_, c);
    }

    void line_feed() {
        if (row_ + 1 < rows_) {
            ++row_;
            return;
        }
        cells_.erase(cells_.begin());
        cells_.emplace_back(index(columns_));
    }

    void error(std::string_view bytes) {
        std::string shown;
        for (const char c : bytes) {
            const auto b = static_cast<unsigned char>(c);
            shown += b < 0x20 || b >= 0x7F ? std::format("\\x{:02x}", b) : std::string(1, c);
        }
        errors_.push_back(shown);
    }

    int columns_;
    int rows_;
    std::vector<Row> cells_;
    int row_ = 0;
    int column_ = 0;
    bool wrap_next_ = false;  // a character is in the last column: the next one wraps
    int bells_ = 0;
    std::vector<std::string> errors_;
    std::string unread_;
};

}  // namespace calc::testing
