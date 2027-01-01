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
    // For Undo, a number, a name and any other sign are one step each, typed or deleted. This is
    // how many changes of the text by type(), erase() or erase_next(), right before the last one,
    // belong to the same step: 1 for the 2 of 12, and 2 for the n of sin, also in xsin, where the
    // s looked like a part of a name xs before.
    std::size_t same_step() const { return step_.changes; }
    // The text that the next key goes on from: what is before the cursor, from the start of the
    // line, or of the parentheses that the cursor is in. 1/2a if that was typed, not 1/2 a.
    TypedText text_before_caret() const { return before_caret().text; }

    // The names that the sheet defines can change with each key.
    void set_names(Names names, std::string parameter);
    // For a copy that is kept for Undo: a sheet can define a thousand names. Before the copy is
    // used, it gets them again.
    void forget_names() { names_ = {}; }

    // One key, such as "x", "(" or " ". False if the line is full: it can have 1000 bytes.
    bool type(std::string_view key);
    // A name that has a key of its own, as on the keypad of the app: "x", "e", or "sin(" with its
    // parenthesis. It goes where a letter goes, but it begins a new name (TypedItem::whole).
    bool type_name(std::string_view name);
    // The cursor is behind the text then, or else before it, as when the next line joins this one.
    bool paste(std::string_view text, bool caret_behind = true);
    std::string copy() const;  // the text of what is selected
    // A matrix with this many empty boxes one below the other and beside each other. If the cursor
    // is in one already, that gets this size, and what still has a box stays. False if the line is
    // full.
    bool put_matrix(std::size_t lines, std::size_t columns);
    // The size of the matrix that the cursor is in, or zeros.
    std::pair<std::size_t, std::size_t> matrix_size() const;
    // Whether a number or a matrix has to come next: behind an =, a + or a (, or in an empty box.
    bool expects_value() const;

    // These return false if there is nothing to do because the cursor is already at the start or
    // the end of the line.
    bool erase();                                                           // ⌫
    bool erase_next();                                                      // Delete ⌦
    bool move(bool forward, bool by_item = false, bool selecting = false);  // ← →, with ⌥ and ⇧

    // ⌘← ⌘→: in a system of equations first to the end of the row, then to that of the line.
    void move_to_end(bool forward, bool selecting = false);
    // Tab and ⇧Tab: to the next empty box; or from one end of an integral, from one number of
    // N(100, 15) or P(85 < X < 115), or from one box of a matrix, to the next, selecting what is
    // there, so that typing replaces it. False if there is none.
    bool move_to_box(bool forward);
    // The lower end of the first integral in the line. False if it has none.
    bool select_lower_end();
    // The first number, or the last one, of the distributions and P( ) in the line, or the width of
    // the bars of a histogram. False if there is none.
    bool select_number(bool first);
    // The start of the row above or below the cursor, for ↑ and ↓: from a numerator to its
    // denominator, from one box of a matrix to the one below it, and from one equation of a system
    // to the next.
    std::optional<Place> row_beside(bool above) const;

    // With the mouse.
    void put_caret(const Place& place);
    void select(const Place& from, const Place& to);
    void select_word(const Place& place);
    void select_all();

    // The cursor leaves the line: the gray parentheses are there now, as if they were typed.
    void finish();
    // What is before and behind the cursor, for Return. Nothing if it is inside of something, such
    // as a fraction or a system of equations, which stays in one piece.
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
    // The equation of a system that a place is in, as items of the line; or else all of the line.
    std::pair<std::size_t, std::size_t> equation_around(const Place& place) const;

    void show(TypedRow line, const Place& caret);
    void find_home();
    void put_by_hand(Place place);
    void leave(std::size_t level);

    // Something else than typing: what is typed or deleted next is a new step to undo.
    void stop_typing();
    void select_row(std::vector<std::size_t> way);
    std::optional<std::vector<std::size_t>> other_end(bool upper) const;
    // The innermost level at which the cursor is in a matrix, or 0.
    std::size_t matrix_level() const;
    bool move_in_matrix(bool forward, const std::optional<Place>& box);
    std::vector<Selection> numbers() const;
    bool is_distribution(const std::vector<TypedItem>& items, std::size_t at) const;
    bool is_chance(const std::vector<TypedItem>& items, std::size_t at) const;
    bool has_width(const std::vector<TypedItem>& items, std::size_t at) const;
    std::optional<Selection> next_number(bool forward) const;
    void select_items(const Selection& items);
    void count_typed(std::string_view key);
    void count_deleted(const std::vector<TypedItem>& items, std::size_t i, bool forward);
    std::size_t length_of_typed(TokenKind sign) const;

    // The text before the cursor in the row at the level `home`, and what is in the denominators
    // and so on around the cursor.
    struct Before {
        std::size_t home = 0;
        TypedText text{};
    };
    Before before_caret() const;

    bool press(std::string_view key, bool whole);
    void type_key(std::string_view key, bool whole);
    void type_sign(std::string_view key, bool fresh = false, bool whole = false);
    static Place end_of_typing(const TypedRow& row, std::vector<std::size_t> way,
                               std::string_view key);
    void type_space();
    bool is_behind_power() const;
    void type_behind(std::string_view key, TokenKind sign, bool closed);
    void type_closing(TokenKind sign);
    void close_group(std::size_t level);
    bool type_comma();
    bool type_next_line();
    bool make_choice_of_two();
    bool closes_bars() const;
    void leave_for_relation(TokenKind sign);
    bool takes_relation(std::size_t level, TokenKind sign) const;
    bool make_name_of_integral(std::string_view key, TokenKind sign);
    bool type_over_selection(std::string_view key, TokenKind sign);

    void erase_selection();
    bool erase_before(Place place);
    bool erase_start_of(Place place);
    bool erase_empty_line(const Place& place, bool forward);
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

    // The step to undo that the last change belongs to. See same_step().
    struct Step {
        enum class Kind { None, Typed, Deleted, DeletedNext } kind = Kind::None;
        std::size_t changes = 0;  // before the last one
        std::size_t left = 0;     // what is left to delete of a number or a name, in bytes
    };
    Step step_;
    Step last_step_;                       // while something is deleted: the one before it
    std::vector<std::size_t> typed_keys_;  // the length of each key since typing began, in bytes
};

}  // namespace calc::sheet
