#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "calc/sheet/reader.hpp"
#include "calc/sheet/typed.hpp"

namespace calc::sheet {

// Where the cursor is in a line.
struct Place {
    // The way from the whole line to the row that it is in: an item, which of its rows, an item of
    // that row, and so on. Empty for the line itself.
    std::vector<std::size_t> way{};
    std::size_t at = 0;  // how many items of the row are before it

    bool operator==(const Place&) const = default;
};

// Items of one row: from `first` up to `last`.
struct Selection {
    std::vector<std::size_t> way{};
    std::size_t first = 0;
    std::size_t last = 0;
};

// The line with the cursor, which is changed key by key while it is seen as in a textbook. The
// rules are in docs/07-mac-app.md, section 3, step 21. In short:
// - A sign goes where it goes in a line that is typed from its start: after 1/2 a + is behind the
//   fraction. But once the cursor was put somewhere with an arrow, a click or Tab, a sign goes
//   there, and nothing else moves.
// - text() always reads back as what is seen, so that is what is calculated.
class Editor {
  public:
    // The cursor is at the end.
    explicit Editor(std::string_view text = {}, Names names = {}, std::string parameter = "x");

    const TypedRow& row() const { return row_; }
    const std::string& text() const { return text_; }
    const Place& caret() const { return caret_; }
    std::optional<Selection> selection() const;
    // Whether a space was just typed. The next letter then starts a new name.
    bool after_space() const { return space_; }

    // The names that the sheet defines can change with each key.
    void set_names(Names names, std::string parameter);

    // One key, such as "x", "(" or " ". False if the line is full: it can have 1000 bytes.
    bool type(std::string_view key);
    // The cursor is behind the text then, or else before it, as when the next line joins this one.
    bool paste(std::string_view text, bool caret_behind = true);
    std::string copy() const;  // the text of what is selected

    // These return false if there is nothing to do because the cursor is already at the start or
    // the end of the line.
    bool erase();                                                           // ⌫
    bool erase_next();                                                      // Delete ⌦
    bool move(bool forward, bool by_item = false, bool selecting = false);  // ← →, with ⌥ and ⇧

    void move_to_end(bool forward, bool selecting = false);  // ⌘← ⌘→
    bool move_to_box(bool forward);                          // Tab and ⇧Tab
    // The row above or below the cursor, for ↑ and ↓: from a numerator to its denominator.
    std::optional<std::vector<std::size_t>> row_beside(bool above) const;

    // With the mouse.
    void put_caret(const Place& place);
    void select(const Place& from, const Place& to);
    void select_word(const Place& place);
    void select_all();

    // The cursor leaves the line: the gray parentheses are there now, as if they were typed.
    void finish();
    // What is before and behind the cursor, for Return. Nothing if it is inside of something, such
    // as a fraction, which stays in one piece.
    std::optional<std::pair<std::string, std::string>> split() const;

    // The places where the cursor can be are counted from left to right. A number that is too large
    // is the last one.
    std::size_t number_of(const Place& place) const;
    Place place(std::size_t number) const;

  private:
    // The line itself is level 0. A denominator in it is level 1, an exponent in that is level 2.
    std::vector<Place> places() const;  // from left to right
    std::size_t levels() const { return caret_.way.size() / 2; }
    const TypedRow& caret_row() const;
    // The fraction, for the denominator that the cursor is in at this level.
    const TypedItem& item_around(std::size_t level) const;
    // How many items are before the cursor in the row at this level, with the one that it is in.
    std::size_t after_caret(std::size_t level) const;

    void show(TypedRow line, const Place& caret);
    void find_home();
    void put_by_hand(Place place);
    void leave(std::size_t level);

    void type_key(std::string_view key);
    void type_sign(std::string_view key, bool fresh = false);
    static Place end_of_typing(const TypedRow& row, std::vector<std::size_t> way,
                               std::string_view key);
    void type_space();
    void type_behind(std::string_view key, TokenKind sign, bool closed);
    void type_closing();
    void close_group(std::size_t level);
    bool type_comma();
    bool closes_bars() const;
    void leave_for_relation();
    bool make_name_of_integral(std::string_view key, TokenKind sign);
    bool type_over_selection(std::string_view key, TokenKind sign);

    void erase_selection();
    bool erase_before(Place place);
    bool erase_start_of(Place place);
    bool erase_behind_row();

    Names names_;
    std::string parameter_;

    std::string text_;
    AddedSigns added_;
    TypedRow row_;
    Place caret_;
    std::optional<Place> anchor_;  // the other end of a selection
    // The next sign goes where it goes if the row at this level is typed from its start up to the
    // cursor. That row is the line itself, or what is in the innermost parentheses, or the one in
    // which the cursor was put by hand.
    std::size_t home_ = 0;
    std::size_t by_hand_ = 0;  // the level of that last one
    bool space_ = false;
    bool closed_ = false;  // a ) was just typed that is not shown: 1/(2x) and then ^2
    bool fresh_ = false;   // int was just typed, and only letters after it
    bool full_ = false;    // the last change was refused, because the line would be too long
};

}  // namespace calc::sheet
