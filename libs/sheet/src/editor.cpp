#include "calc/sheet/editor.hpp"

#include <algorithm>
#include <iterator>
#include <span>
#include <utility>

#include "calc/expr/limits.hpp"
#include "probability.hpp"
#include "typed_rows.hpp"

namespace calc::sheet {
namespace {

using Way = std::vector<std::size_t>;
using Items = std::vector<TypedItem>;

// ---- Rows ----

Way first_levels(const Way& way, std::size_t levels) {
    return {way.begin(), way.begin() + static_cast<std::ptrdiff_t>(2 * levels)};
}

Way inside(Way way, std::size_t item, std::size_t row) {
    way.push_back(item);
    way.push_back(row);
    return way;
}

const TypedRow& row_at(const TypedRow& line, const Way& way) {
    const TypedRow* row = &line;
    for (std::size_t i = 0; i < way.size(); i += 2) row = &row->items[way[i]].rows[way[i + 1]];
    return *row;
}
TypedRow& row_at(TypedRow& line, const Way& way) {
    return const_cast<TypedRow&>(row_at(std::as_const(line), way));
}

// Takes the items from `first` on out of a row.
Items take_from(TypedRow& row, std::size_t first) {
    const auto begin = row.items.begin() + static_cast<std::ptrdiff_t>(first);
    Items taken(std::make_move_iterator(begin), std::make_move_iterator(row.items.end()));
    row.items.erase(begin, row.items.end());
    return taken;
}

void insert(TypedRow& row, std::size_t at, Items items) {
    row.items.insert(row.items.begin() + static_cast<std::ptrdiff_t>(at),
                     std::make_move_iterator(items.begin()), std::make_move_iterator(items.end()));
}

void insert(TypedRow& row, std::size_t at, TypedItem item) {
    row.items.insert(row.items.begin() + static_cast<std::ptrdiff_t>(at), std::move(item));
}

// θ and π are typed as words, so they need a space beside the letters of another name: theta and
// radius would make one word otherwise, in which there is no θ.
void keep_apart(const TypedItem& left, TypedItem& right) {
    const auto is_typed_as_word = [](const TypedItem& item) {
        return item.kind == TypedKind::Letter && item.typed != item.text;
    };
    if (!is_in_name(left) || !is_in_name(right) || right.kind == TypedKind::Lowered) return;
    if (is_typed_as_word(left) || is_typed_as_word(right)) right.space = true;
}

void drop(TypedRow& row, std::size_t first, std::size_t last) {
    row.items.erase(row.items.begin() + static_cast<std::ptrdiff_t>(first),
                    row.items.begin() + static_cast<std::ptrdiff_t>(last));
}

// The end of the name, the number or the fraction that is at items[i], or its start.
std::size_t end_of_item(const Items& items, std::size_t i) {
    ++i;
    while (i < items.size() && items[i].joined) ++i;
    return i;
}
std::size_t start_of_item(const Items& items, std::size_t i) {
    while (i > 0 && items[i].joined) --i;
    return i;
}

// How long the items from `first` up to `last` are as they are typed: 2 for π, which is pi. The _
// of v_max does not count: it is only seen until the m is typed.
std::size_t typed_length(const Items& items, std::size_t first, std::size_t last) {
    std::size_t length = 0;
    for (std::size_t i = first; i < last; ++i) {
        if (items[i].typed != "_") length += items[i].typed.size();
    }
    return length;
}

TypedItem group_of(Items items) {
    TypedItem group{.kind = TypedKind::Parentheses, .typed = "("};
    group.rows.push_back({.items = std::move(items)});
    return group;
}

// The items of a row that comes out of a fraction, an exponent or a root: in parentheses if it is
// a sum, so that x+1 times 2 is not x+1·2.
Items loose(TypedRow row) {
    if (row.items.empty() || is_one_term(row) || row.items.size() == 1) return std::move(row.items);
    Items items;
    items.push_back(group_of(std::move(row.items)));
    return items;
}

bool is_empty_integral(const TypedItem& item) {
    return item.kind == TypedKind::Integral &&
           std::ranges::all_of(item.rows, [](const TypedRow& row) { return row.items.empty(); });
}

bool has_index(const TypedItem& item) {
    return item.kind == TypedKind::Root && item.rows.size() == 2;
}

// A fraction or 10 nCr 3.
bool is_two_rows(const TypedItem& item) {
    return item.kind == TypedKind::Fraction || item.kind == TypedKind::Choice;
}

// Where the number, the name, the f(x), the L[2] or the (x+1) starts that ends before items[end],
// with its exponents: 0 for sin²(x)³.
std::size_t start_of_value(const Items& items, std::size_t end) {
    const auto before_marks = [&](std::size_t i) {
        while (i > 0 &&
               (items[i - 1].kind == TypedKind::Power || items[i - 1].kind == TypedKind::Mark)) {
            --i;
        }
        return i;
    };
    std::size_t i = before_marks(end);
    if (i == 0) return 0;
    i = start_of_item(items, i - 1);
    if (!is_group(items[i])) return i;
    const bool index = items[i].kind == TypedKind::Brackets && !items[i].space && i > 0 &&
                       (is_in_name(items[i - 1]) || is_group(items[i - 1]));
    if (index) return start_of_value(items, i);
    const std::size_t name = before_marks(i);
    const bool called = name > 0 && items[name - 1].kind == TypedKind::Upright;
    return called ? start_of_item(items, name - 1) : i;
}

// Whether what is typed at the end of this row of an item can leave it: from a denominator, an
// exponent, a root or the k of n nCr k, but not from a numerator, from parentheses, or from an end
// of an integral.
bool can_leave(const TypedItem& item, std::size_t row) {
    switch (item.kind) {
        case TypedKind::Fraction:
        case TypedKind::Choice:
            return row == 1 && !is_open_call(item);
        case TypedKind::Power:
            return true;
        case TypedKind::Root:
            return !has_index(item);
        default:
            return false;
    }
}

template <typename Visit>
void visit_places(const TypedRow& row, Place& place, const Visit& visit) {
    const std::size_t depth = place.way.size();
    for (std::size_t i = 0; i <= row.items.size(); ++i) {
        place.at = i;
        visit(std::as_const(place), row);
        if (i == row.items.size()) break;
        for (std::size_t k = 0; k < row.items[i].rows.size(); ++k) {
            const std::size_t r = row_in_order(row.items[i], k);
            place.way = inside(std::move(place.way), i, r);
            visit_places(row.items[i].rows[r], place, visit);
            place.way.resize(depth);
        }
    }
}

// ---- Finding the cursor again after the text was read ----

// What a place is in: a denominator, an exponent in it, and so on.
using Surroundings = std::vector<std::pair<TypedKind, std::size_t>>;

Surroundings surroundings(const TypedRow& line, const Way& way) {
    Surroundings all;
    const TypedRow* row = &line;
    for (std::size_t i = 0; i < way.size(); i += 2) {
        const TypedItem& item = row->items[way[i]];
        all.emplace_back(item.kind, way[i + 1]);
        row = &item.rows[way[i + 1]];
    }
    return all;
}

// Where the Caret of a line is.
std::optional<Place> find_caret(const TypedRow& row) {
    for (std::size_t i = 0; i < row.items.size(); ++i) {
        if (is_caret(row.items[i])) return Place{.at = i};
        for (std::size_t r = 0; r < row.items[i].rows.size(); ++r) {
            if (std::optional<Place> place = find_caret(row.items[i].rows[r])) {
                place->way.insert(place->way.begin(), {i, r});
                return place;
            }
        }
    }
    return std::nullopt;
}

// The place at this offset in the text. Several can be there, as at the end of 1/2: then the one
// that is in what `wanted` says.
Place place_at(const TypedRow& line, std::size_t offset, const Surroundings& wanted) {
    Place best;
    std::ptrdiff_t best_score = -1;
    std::size_t best_offset = 0;
    Place place;
    visit_places(line, place, [&](const Place& here, const TypedRow& row) {
        const std::size_t at = here.at == 0 ? row.from : row.items[here.at - 1].to;
        if (at > offset || (best_score >= 0 && at < best_offset)) return;
        const Surroundings around = surroundings(line, here.way);
        const auto [end, _] = std::ranges::mismatch(around, wanted);
        const std::ptrdiff_t same = end - around.begin();
        const std::ptrdiff_t score = 1000 + 2 * same - std::ssize(around);
        if (best_score < 0 || at > best_offset || score > best_score) {
            best = here;
            best_score = score;
            best_offset = at;
        }
    });
    return best;
}

// ---- Keys ----

bool is_relation(TokenKind kind) {
    switch (kind) {
        case TokenKind::Equals:
        case TokenKind::Tilde:
        case TokenKind::Less:
        case TokenKind::LessEqual:
        case TokenKind::Greater:
        case TokenKind::GreaterEqual:
            return true;
        default:
            return false;
    }
}

// Whether this sign closes the ( [ or | of a group.
bool closes_group(TokenKind sign, const TypedItem& group) {
    const bool brackets = group.kind == TypedKind::Brackets || group.kind == TypedKind::Matrix;
    return sign == TokenKind::Close          ? !brackets
           : sign == TokenKind::CloseBracket ? brackets
                                             : group.kind == TypedKind::Bars;
}

// The sign of a key; End for a space, and Unknown for several signs, such as a pasted text or ².
TokenKind sign_of(std::string_view key) {
    const std::vector<Token> tokens = all_tokens(key);
    return tokens.size() == 1   ? TokenKind::End
           : tokens.size() == 2 ? tokens.front().kind
                                : TokenKind::Unknown;
}

// Whether a key is the ; that starts the next line of a matrix. Outside of [ ], it is a comma.
bool starts_line(std::string_view key) {
    return all_tokens("[" + std::string(key))[1].kind == TokenKind::Semicolon;
}

// Whether a key gives a finished exponent, as the ² of some keyboards and the ², ⁻¹ and ᵀ of the
// app's keypad do.
bool is_raised(std::string_view key) {
    const std::vector<Token> tokens = all_tokens(key);
    return tokens.size() > 4 && tokens[0].kind == TokenKind::Caret &&
           tokens[1].kind == TokenKind::Open &&
           std::ranges::find(tokens, TokenKind::Close, &Token::kind) == tokens.end() - 2;
}

// The exponent of such a key.
TypedItem power_of(std::string_view key) { return read_typed(key, {}, "x", false).items.front(); }

// Letters that come next to each other when what was between them is deleted make a new name, as
// in any text. But not with the name of a function: a·tan(x) without the · is not atan(x).
void keep_function_apart(TypedRow& row, std::size_t at) {
    if (at == 0 || at >= row.items.size()) return;
    const TypedItem& left = row.items[at - 1];
    TypedItem& right = row.items[at];
    if (right.joined || !is_in_name(left) || !is_in_name(right)) return;
    if (left.kind == TypedKind::Upright || right.kind == TypedKind::Upright) right.space = true;
}

}  // namespace

std::size_t row_in_order(const TypedItem& item, std::size_t k) {
    return has_index(item) ? 1 - k : k;
}

// ---- The line ----

Editor::Editor(std::string_view text, Names names, std::string parameter)
    : names_(std::move(names)), parameter_(std::move(parameter)), text_(text) {
    row_ = read_typed(text_, names_, parameter_);
    TypedRow line = row_;
    tidy(line);
    // A space that has to be there, as in 1/2 x, was not typed by anybody.
    const TypedText written = write_typed(line);
    TypedRow again = read_typed(written.text, names_, parameter_, true, written.added);
    if (look_same(row_, again)) {
        row_ = std::move(again);
        added_ = written.added;
    }
    caret_.at = row_.items.size();
}

void Editor::set_names(Names names, std::string parameter) {
    names_ = std::move(names);
    parameter_ = std::move(parameter);
    const TypedRow before = std::exchange(row_, {});
    row_ = read_typed(text_, names_, parameter_, true, added_);
    const auto moved = [&](const Place& place) {
        const TypedRow& row = row_at(before, place.way);
        const std::size_t offset = place.at == 0 ? row.from : row.items[place.at - 1].to;
        return place_at(row_, offset, surroundings(before, place.way));
    };
    caret_ = moved(caret_);
    if (anchor_) anchor_ = moved(*anchor_);
    find_home();
}

const TypedRow& Editor::caret_row() const { return row_at(row_, caret_.way); }

const TypedItem& Editor::item_around(std::size_t level) const {
    return row_at(row_, first_levels(caret_.way, level - 1)).items[caret_.way[2 * (level - 1)]];
}

std::size_t Editor::after_caret(std::size_t level) const {
    return level == levels() ? caret_.at : caret_.way[2 * level] + 1;
}

std::pair<std::size_t, std::size_t> Editor::equation_around(const Place& place) const {
    const Items& items = row_.items;
    std::size_t first = place.way.empty() ? place.at : place.way[0];
    std::size_t last = first;
    while (first > 0 && items[first - 1].kind != TypedKind::NextRow) --first;
    while (last < items.size() && items[last].kind != TypedKind::NextRow) ++last;
    return {first, last};
}

// Shows a line that was put together from parts, with the cursor at `caret`.
void Editor::show(TypedRow line, const Place& caret) {
    anchor_.reset();
    insert(row_at(line, caret.way), caret.at, TypedItem{.kind = TypedKind::Caret});
    tidy(line);

    // Letters that have come next to each other can be a name now: p and i are π.
    const TypedText together = write_letters_together(line);
    const Surroundings around = surroundings(line, find_caret(line)->way);
    TypedRow read = read_typed(together.text, names_, parameter_, true, together.added);
    const Place place = place_at(read, together.caret, around);
    insert(row_at(read, place.way), place.at, TypedItem{.kind = TypedKind::Caret});
    tidy(read);

    const TypedText written = write_typed(read);
    if (written.text.size() > expr::kMaxInputLength &&
        written.text.size() > write_typed(row_).text.size()) {
        full_ = true;  // it could not be calculated, so it does not get longer
        return;
    }
    const Surroundings inner = surroundings(read, find_caret(read)->way);
    row_ = read_typed(written.text, names_, parameter_, true, written.added);
    caret_ = place_at(row_, written.caret, inner);
    text_ = written.text;
    added_ = written.added;
    by_hand_ = std::min(by_hand_, levels());
    find_home();
}

void Editor::find_home() {
    by_hand_ = std::min(by_hand_, levels());
    home_ = by_hand_;
    for (std::size_t level = levels(); level > home_; --level) {
        const Way way = first_levels(caret_.way, level);
        if (!can_leave(item_around(level), way.back())) home_ = level;
        if (after_caret(level) < row_at(row_, way).items.size()) home_ = level;
    }
}

void Editor::put_by_hand(Place place) {
    caret_ = std::move(place);
    by_hand_ = levels();
    find_home();
}

void Editor::leave(std::size_t level) {
    caret_.at = caret_.way[2 * (level - 1)] + 1;
    caret_.way = first_levels(caret_.way, level - 1);
}

// ---- Typing ----

bool Editor::type(std::string_view key) { return press(key, false); }

bool Editor::type_name(std::string_view name) { return press(name, true); }

// `whole` says that the key is a name of its own.
bool Editor::press(std::string_view key, bool whole) {
    full_ = false;
    const std::string before = text_;
    type_key(key, whole);
    if (text_ == before) {
        step_ = {};  // the cursor has only moved, as with a space, or the line is full
    } else {
        count_typed(key);
    }
    return !full_;
}

void Editor::type_key(std::string_view key, bool whole) {
    const TokenKind sign = sign_of(key);
    const bool closed = std::exchange(closed_, false);
    const bool fresh = std::exchange(fresh_, false);
    if (anchor_ && type_over_selection(key, sign)) return;
    switch (sign) {
        case TokenKind::End:
            return type_space();
        case TokenKind::Open:
            // int(x^2, 0, 1): what is integrated comes first. The next ( is one of it.
            if (levels() > 0 && caret_.way.back() == 0 &&
                is_empty_integral(item_around(levels()))) {
                return put_by_hand({.way = inside(first_levels(caret_.way, levels() - 1),
                                                  caret_.way[caret_.way.size() - 2], 2)});
            }
            break;
        case TokenKind::Close:
        case TokenKind::CloseBracket:
            return type_closing(sign);
        case TokenKind::Comma:
            if (starts_line(key) ? type_next_line() : type_comma()) return;
            break;
        case TokenKind::Bar:
            if (closes_bars()) return type_closing(sign);
            break;
        case TokenKind::Unknown:
            // Two points are already the … of [1...10], and the third one belongs to it.
            if (key == "." && caret_.at > 0 &&
                caret_row().items[caret_.at - 1].kind == TypedKind::Dots) {
                return;
            }
            if (is_raised(key) && (closed || home_ == levels() || is_behind_power())) {
                return type_behind(key, sign, closed);
            }
            break;
        case TokenKind::Caret:
        case TokenKind::Degree:
        case TokenKind::Prime:
        case TokenKind::Factorial:
            if (closed || home_ == levels()) return type_behind(key, sign, closed);
            break;
        default:
            if (fresh && !whole && make_name_of_integral(key, sign)) return;
            if (is_relation(sign)) leave_for_relation(sign);
            break;
    }
    type_sign(key, fresh, whole);
}

bool Editor::is_behind_power() const {
    return caret_.at > 0 && caret_row().items[caret_.at - 1].kind == TypedKind::Power;
}

Editor::Before Editor::before_caret() const {
    for (std::size_t home = home_;; ++home) {
        const Way way = first_levels(caret_.way, home);
        TypedRow left = row_at(row_, way);
        const Items right = take_from(left, after_caret(home));
        const TypedRow row = left;
        const Place inner{.way = Way(caret_.way.begin() + static_cast<std::ptrdiff_t>(way.size()),
                                     caret_.way.end()),
                          .at = caret_.at};
        insert(row_at(left, inner.way), inner.at, TypedItem{.kind = TypedKind::Caret});

        // What the exponent behind the cursor belongs to, if there is one, stays where it is.
        const bool raised = !right.empty() && (right.front().kind == TypedKind::Power ||
                                               right.front().kind == TypedKind::Mark);
        for (const bool as_typed : {true, false}) {
            if (as_typed && raised) continue;
            TypedText text = write_before_caret(left, as_typed);
            text.added.closing.clear();
            // The line can have changed since it was typed. And after 1/(x+1 the text 1/x+1 does
            // not say that the 1 is below the line: then the sign goes where the cursor is.
            if (look_same(read_typed(text.text, names_, parameter_, home == 0, text.added), row) ||
                (!as_typed && home == levels())) {
                return {.home = home, .text = std::move(text)};
            }
        }
    }
}

// Types a sign as if the row at home_ was typed from its start up to the cursor.
void Editor::type_sign(std::string_view key, bool fresh, bool whole) {
    // The space that was typed before it says something only if the sign goes on with a name or a
    // number: Unknown is the . of .5. And A [5, 1] is a product, but A[5, 1] is a number of A.
    const TokenKind sign = sign_of(key);
    const TypedItem* const last_item = caret_.at > 0 ? &caret_row().items[caret_.at - 1] : nullptr;
    const bool after_group = last_item != nullptr && is_group(*last_item);
    const bool apart =
        sign == TokenKind::OpenBracket
            ? after_group || (last_item != nullptr && is_in_name(*last_item))
            : !after_group && (sign == TokenKind::Word || sign == TokenKind::Number ||
                               sign == TokenKind::Unknown);
    const std::string typed = (std::exchange(space_, false) && apart ? " " : "") + std::string(key);

    Before before = before_caret();
    const Way way = first_levels(caret_.way, before.home);
    TypedRow line = row_;
    TypedRow& row = row_at(line, way);
    Items right = take_from(row, after_caret(before.home));
    if (whole) {
        before.text.added.wholes.push_back(before.text.text.size() + typed.size() - key.size());
        // It does not go on with the letters behind it either: x before speed is not xspeed.
        if (!right.empty() && is_in_name(right.front()) &&
            right.front().kind != TypedKind::Lowered) {
            right.front().joined = false;
            right.front().whole = true;
        }
    }
    TypedRow now = read_typed(before.text.text + typed, names_, parameter_, before.home == 0,
                              before.text.added);
    row.items = std::move(now.items);
    row.after_result = now.after_result;
    Place caret = end_of_typing(row, way, key);
    // A ( takes what is behind it, up to the end of the row.
    TypedRow& last = row_at(line, caret.way);
    const bool opened =
        caret.way.size() == way.size() + 2 && last.items.empty() && is_group(row.items.back());
    insert(opened ? last : row, opened ? 0 : row.items.size(), std::move(right));
    show(std::move(line), caret);

    const TypedItem* around = levels() > 0 ? &item_around(levels()) : nullptr;
    fresh_ = around != nullptr && around->kind == TypedKind::Integral &&
             (fresh || is_empty_integral(*around)) && caret_.way.back() == 0;
}

// Where the cursor is after a key: at the end of the row, or in what the key has started there.
Place Editor::end_of_typing(const TypedRow& row, Way way, std::string_view key) {
    const TypedRow* end = &row;
    while (!end->items.empty()) {
        const TypedItem& item = end->items.back();
        std::size_t next = item.rows.size() - 1;
        if (is_empty_integral(item) && item.typed.ends_with(key)) {
            next = 0;
        } else if (!item.open || item.rows.empty()) {
            break;
        } else if (is_two_rows(item) && item.rows[0].items.empty() && !item.rows[0].after_result &&
                   (key == "/" || (item.kind == TypedKind::Choice && item.rows[1].items.empty()))) {
            next = 0;  // the numerator, or the 10 of nCr(10, 3), has to be typed first
        } else if (has_index(item)) {
            next = 0;
        }
        way = inside(std::move(way), end->items.size() - 1, next);
        end = &item.rows[next];
    }
    return {.way = std::move(way), .at = end->items.size()};
}

void Editor::type_space() {
    const TypedRow& row = caret_row();
    if (caret_.at < row.items.size()) {  // between two letters: they are two names now
        if (caret_.at == 0 || !is_in_name(row.items[caret_.at - 1]) ||
            !is_in_name(row.items[caret_.at])) {
            return;
        }
        TypedRow line = row_;
        TypedItem& next = row_at(line, caret_.way).items[caret_.at];
        next.space = true;
        next.joined = false;
        return show(std::move(line), caret_);
    }
    if (row.items.empty()) {
        // 10 nCr k: without the space, nCrk is one name.
        space_ = levels() > 0 && is_open_part(item_around(levels())) &&
                 item_around(levels()).kind == TypedKind::Choice && caret_.way.back() == 1;
        return;
    }
    if (levels() > home_) {
        // But not in 1/sin x and 1/sin^2 x: the function takes what comes next.
        const auto takes_next = [this] {
            return caret_.at == caret_row().items.size() && ends_with_builtin(caret_row().items);
        };
        while (levels() > home_ && !takes_next()) leave(levels());
        space_ = takes_next();
        return;
    }
    if (levels() > 0) {
        const TypedItem& around = item_around(levels());
        const std::size_t part = caret_.way.back();
        if (can_leave(around, part)) {
            leave(levels());
            by_hand_ = levels();
            return find_home();
        }
        if ((is_two_rows(around) && part == 0) ||
            (around.kind == TypedKind::Integral && part < 2)) {
            Place next{.way = caret_.way};
            ++next.way.back();
            next.at = row_at(row_, next.way).items.size();
            return put_by_hand(std::move(next));
        }
    }
    const TypedItem& last = row.items.back();
    space_ = caret_.at > 0 && (is_in_name(last) || is_digit(last) || is_group(last));
}

// A ^, a ², a °, a ′ or a ! behind something that is finished. `closed` says that a ) has just been
// typed that is not shown, as in 1/(2x): then it belongs to what is in the parentheses, as in any
// text.
void Editor::type_behind(std::string_view key, TokenKind sign, bool closed) {
    space_ = false;
    TypedRow line = row_;
    Place caret = caret_;
    if (closed) {
        const TypedItem& item = row_at(line, caret.way).items[caret.at - 1];
        caret = {.way = inside(std::move(caret.way), caret.at - 1, item.rows.size() - 1)};
        TypedRow& part = row_at(line, caret.way);
        TypedItem group = group_of(std::exchange(part.items, {}));
        part.items.push_back(std::move(group));
        caret.at = 1;
    }
    TypedRow& row = row_at(line, caret.way);
    if (sign != TokenKind::Caret) {
        const bool square = is_raised(key);
        const bool raised = caret.at > 0 && row.items[caret.at - 1].kind == TypedKind::Power;
        // (2³)!, because 2^3! is 2^(3!), and (x²)²
        if ((sign == TokenKind::Factorial || square) && raised) {
            const Items behind = take_from(row, caret.at);
            const std::size_t start = start_of_value(row.items, caret.at);
            row.items.push_back(group_of(take_from(row, start)));
            caret.at = row.items.size();
            insert(row, caret.at, behind);
        }
        const char* const text = sign == TokenKind::Factorial ? "!"
                                 : sign == TokenKind::Prime   ? "′"
                                                              : "°";
        insert(row, caret.at,
               square
                   ? power_of(key)
                   : TypedItem{.kind = TypedKind::Mark, .text = text, .typed = std::string(key)});
        ++caret.at;
        return show(std::move(line), caret);
    }
    if (caret.at > 0 && row.items[caret.at - 1].kind == TypedKind::Power) {
        caret.way = inside(std::move(caret.way), caret.at - 1, 0);
        caret.at = row.items[caret.at - 1].rows[0].items.size();
        return put_by_hand(std::move(caret));
    }
    insert(row, caret.at,
           TypedItem{.kind = TypedKind::Power, .typed = "^", .open = true, .rows = {{}}});
    caret.way = inside(std::move(caret.way), caret.at, 0);
    caret.at = 0;
    show(std::move(line), caret);
}

// A ), a ] or a second |.
void Editor::type_closing(TokenKind sign) {
    space_ = false;
    // In mean([3, 5) the ) also closes what is open inside of its parentheses. But one without its
    // ( closes a [.
    bool found = false;
    for (std::size_t level = levels(); level > 0 && !found; --level) {
        found = is_group(item_around(level)) && closes_group(sign, item_around(level));
    }
    for (std::size_t level = levels(); level > 0; --level) {
        const TypedItem& around = item_around(level);
        if (is_group(around) && (!found || closes_group(sign, around))) return close_group(level);
        if (around.kind == TypedKind::Integral) {
            const Way way = first_levels(caret_.way, level);
            for (const std::size_t next : {(way.back() + 1) % 3, (way.back() + 2) % 3}) {
                if (!around.rows[next].items.empty()) continue;
                Place place{.way = way};
                place.way.back() = next;
                return put_by_hand(std::move(place));
            }
        }
        if (is_open_call(around) && caret_.way[2 * level - 1] == 0 &&
            around.rows[1].items.empty()) {
            return put_by_hand({.way = inside(first_levels(caret_.way, level - 1),
                                              caret_.way[2 * (level - 1)], 1)});
        }
        if (around.kind == TypedKind::Integral || has_index(around) || is_open_call(around)) {
            leave(level);
            return find_home();
        }
    }
    if (levels() == 0) return type_sign(sign == TokenKind::Close ? ")" : "]");  // of nothing
    leave(levels());
    by_hand_ = std::min(by_hand_, levels());
    find_home();
}

void Editor::close_group(std::size_t level) {
    TypedRow line = row_;
    const Way way = first_levels(caret_.way, level);
    Place caret{.way = first_levels(caret_.way, level - 1), .at = way[way.size() - 2] + 1};
    TypedRow& row = row_at(line, caret.way);
    row.items[caret.at - 1].open = false;
    if (row.items[caret.at - 1].kind != TypedKind::Matrix &&
        way.back() + 1 == row.items[caret.at - 1].rows.size()) {
        // What is behind the cursor is not in the parentheses any more.
        insert(row, caret.at, take_from(row.items[caret.at - 1].rows.back(), after_caret(level)));
    }
    for (std::size_t inner = level + 1; inner <= levels(); ++inner) {  // the ] of mean([3, 5)
        TypedItem& around =
            row_at(line, first_levels(caret_.way, inner - 1)).items[caret_.way[2 * (inner - 1)]];
        if (is_group(around)) around.open = false;
    }
    // All of a denominator, an exponent or a root: the parentheses only said how far it goes.
    TypedItem& group = row.items[caret.at - 1];
    const bool whole = row.items.size() == 1 && level > 1 && group.rows.size() == 1 &&
                       group.kind == TypedKind::Parentheses &&
                       can_leave(item_around(level - 1), caret.way.back());
    if (whole) {
        closed_ = item_around(level - 1).kind != TypedKind::Root;
        Items items = std::move(group.rows[0].items);
        row.items = std::move(items);
        const std::size_t item = caret.way[caret.way.size() - 2];
        caret = {.way = first_levels(caret.way, level - 2), .at = item + 1};
        row_at(line, caret.way).items[item].open = false;
    }
    show(std::move(line), caret);
}

// A , starts the next value: in f(x, y), in root(8, 3) and in int(x^2, 0, 1). Returns false if it
// is of the whole line, as in y = x^2, 0 ≤ x ≤ 1.
bool Editor::type_comma() {
    space_ = false;
    if (make_choice_of_two()) return true;
    TypedRow line = row_;
    for (std::size_t level = levels(); level > 0; --level) {
        Place next{.way = first_levels(caret_.way, level)};
        TypedItem& around =
            row_at(line, first_levels(caret_.way, level - 1)).items[caret_.way[2 * (level - 1)]];
        const std::size_t part = next.way.back();
        if (around.kind == TypedKind::Bars) {
            around.open = false;
        } else if (around.kind == TypedKind::Matrix) {
            const std::size_t columns = columns_of(around);
            if ((part + 1) % columns != 0) {
                select_row(inside(first_levels(caret_.way, level - 1), caret_.way[2 * (level - 1)],
                                  part + 1));
                return true;
            }
            // Behind the last column comes a new one.
            Items rest = take_from(around.rows[part], after_caret(level));
            const std::size_t line_number = part / columns;
            for (std::size_t k = lines_of(around); k > 0; --k) {
                around.rows.emplace(around.rows.begin() + static_cast<std::ptrdiff_t>(k * columns));
            }
            around.text = std::to_string(columns + 1);
            next.way.back() = part + line_number + 1;
            around.rows[next.way.back()].items = std::move(rest);
            show(std::move(line), next);
            return true;
        } else if (is_group(around)) {
            next.way.back() = part + 1;
            Items rest = take_from(around.rows[part], after_caret(level));
            if (!rest.empty() || part + 1 == around.rows.size()) {
                around.rows.insert(around.rows.begin() + static_cast<std::ptrdiff_t>(part + 1),
                                   TypedRow{.items = std::move(rest)});
            }
            show(std::move(line), next);
            return true;
        } else if (has_index(around) || is_open_call(around)) {
            next.way.back() = 1;
            next.at = around.rows[1].items.size();
            put_by_hand(std::move(next));
            return true;
        } else if (around.kind == TypedKind::Integral) {
            // As in int(x^2, 0, 1), where what is integrated comes first.
            if (part == 1 && !around.rows[2].items.empty()) {
                if (single(around.rows[0]) != Single::Name) return true;
                // int(x^2, x, 0, 1), as fnInt on a TI-84: the first one was the x of dx
                TypedRow& body = around.rows[2];
                body.items.push_back(
                    {.kind = TypedKind::Differential, .text = "d", .typed = "d", .space = true});
                insert(body, body.items.size(), std::exchange(around.rows[0].items, {}));
                around.rows[0].items = std::exchange(around.rows[1].items, {});
                show(std::move(line), next);
                return true;
            }
            next.way.back() = part == 2 ? 0 : part + 1;
            next.at = around.rows[next.way.back()].items.size();
            put_by_hand(std::move(next));
            return true;
        }
    }
    if (levels() > 0) {
        leave(1);
        by_hand_ = 0;
        row_ = std::move(line);
        find_home();
    }
    return false;
}

// A ; starts the next line of a matrix: of [2, 1 it makes one. Returns false if the cursor is not
// between [ and ], or in something in them that a ; is a comma in, such as root(8; 3).
bool Editor::type_next_line() {
    space_ = false;
    TypedRow line = row_;
    std::size_t level = levels();
    for (; level > 0; --level) {
        const TypedItem& around = item_around(level);
        if (around.kind == TypedKind::Brackets || around.kind == TypedKind::Matrix) break;
        if (around.kind == TypedKind::Parentheses || around.kind == TypedKind::Integral ||
            has_index(around) || is_open_call(around)) {
            return type_comma();
        }
        row_at(line, first_levels(caret_.way, level - 1)).items[caret_.way[2 * (level - 1)]].open =
            around.open && around.kind != TypedKind::Bars;
    }
    if (level == 0) return type_comma();
    Place next{.way = first_levels(caret_.way, level)};
    const std::size_t part = next.way.back();
    TypedItem& around =
        row_at(line, first_levels(caret_.way, level - 1)).items[caret_.way[2 * (level - 1)]];
    if (around.kind == TypedKind::Matrix) {
        const std::size_t columns = columns_of(around);
        next.way.back() = (part / columns + 1) * columns;
        if (next.way.back() < around.rows.size()) {
            select_row(std::move(next.way));
            return true;
        }
        Items rest = take_from(around.rows[part], after_caret(level));
        around.rows.resize(around.rows.size() + columns);
        around.rows[next.way.back()].items = std::move(rest);
    } else {
        // What is behind the cursor goes to the second line: [2, 1, 3, 4] becomes [2, 1; 3, 4].
        std::vector<std::vector<TypedRow>> lines(2);
        Items rest = take_from(around.rows[part], after_caret(level));
        const auto behind = around.rows.begin() + static_cast<std::ptrdiff_t>(part) + 1;
        if (!rest.empty() || behind == around.rows.end()) {
            lines[1].push_back({.items = std::move(rest)});
        }
        std::ranges::move(behind, around.rows.end(), std::back_inserter(lines[1]));
        around.rows.erase(behind, around.rows.end());
        // Typed right behind a comma, the ; takes its place.
        if (part > 0 && around.rows.back().items.empty() && !lines[1][0].items.empty()) {
            around.rows.pop_back();
        }
        lines[0] = std::move(around.rows);
        make_matrix(around, std::move(lines));
        next.way.back() = columns_of(around);
    }
    show(std::move(line), next);
    return true;
}

// 2 nCr(10 is 2 nCr 10 at first. A comma behind it says that it is 2 times nCr(10, …). And where n
// and r are numbers of the sheet, nCr(10 is the number n nCr r times 10 at first.
bool Editor::make_choice_of_two() {
    if (levels() == 0 || after_caret(levels()) == 0) return false;
    TypedRow line = row_;
    Way way = first_levels(caret_.way, levels() - 1);
    std::size_t at = caret_.way[2 * (levels() - 1)];
    const TypedItem& group = row_at(line, way).items[at];
    if (group.kind != TypedKind::Parentheses || group.rows.size() != 1 || !group.open) return false;
    std::vector<TypedRow> rows(2);
    rows[0] = group.rows[0];
    rows[1].items = take_from(rows[0], caret_.at);
    Items before;  // the 2
    std::size_t first = at;
    const auto is_name = [](const TypedRow& row, std::string_view name) {
        return row.items.size() == 1 && row.items[0].typed == name;
    };
    if (at > 0) {
        const TypedItem& left = row_at(line, way).items[at - 1];
        if (left.kind != TypedKind::Choice || is_open_call(left) || !is_name(left.rows[0], "n") ||
            !is_name(left.rows[1], "r")) {
            return false;
        }
        --first;
    } else {
        if (way.empty() || way.back() != 1) return false;
        const std::size_t choice = way[way.size() - 2];
        const Way outside = first_levels(way, way.size() / 2 - 1);
        const TypedItem& around = row_at(line, outside).items[choice];
        if (!is_open_part(around) || around.kind != TypedKind::Choice) return false;
        before = loose(around.rows[0]);
        if (!before.empty()) before.front().space = around.space;
        way = outside;
        first = at = choice;
    }
    TypedRow& row = row_at(line, way);
    const TypedItem& sign = row.items[first];
    TypedItem made{.kind = TypedKind::Choice,
                   .text = sign.text,
                   .typed = sign.typed + "(",
                   .space = first < at && sign.space,
                   .open = true,
                   .rows = std::move(rows)};
    drop(row, first, at + 1);
    insert(row, first, std::move(made));
    const std::size_t count = before.size();
    insert(row, first, std::move(before));
    show(std::move(line), {.way = inside(std::move(way), first + count, 1)});
    return true;
}

// Whether a | closes the bars that the cursor is in: only if there is something before it.
bool Editor::closes_bars() const {
    const TypedRow& row = caret_row();
    const std::span<const TypedItem> left = std::span(row.items).first(caret_.at);
    if (left.empty() || !is_operand(left.back()) || ends_with_builtin(left)) return false;
    for (std::size_t level = levels(); level > 0; --level) {
        if (item_around(level).kind == TypedKind::Bars) return true;
        if (!can_leave(item_around(level), caret_.way[2 * level - 1])) return false;
    }
    return false;
}

// An = or a < is between two sides of the whole line: f(x = is f(x) =. Or it is between those of
// P(85 < X < 115): P(X < a = is P(X < a) =.
void Editor::leave_for_relation(TokenKind sign) {
    if (levels() == 0) return;
    TypedRow line = row_;
    std::size_t level = levels();
    for (; level > 0; --level) {
        const Way way = first_levels(caret_.way, level);
        TypedItem& around = row_at(line, first_levels(way, level - 1)).items[way[way.size() - 2]];
        if (takes_relation(level, sign)) break;
        const bool last = way.back() + 1 == around.rows.size();
        if (!last || after_caret(level) < around.rows[way.back()].items.size()) return;
        if (is_group(around)) around.open = false;
    }
    if (level == levels()) return;
    leave(level + 1);
    by_hand_ = std::min(by_hand_, level);
    row_ = std::move(line);
    find_home();
}

// Whether the row that the cursor is in at this level is that of a P( ) to which an = or a < that
// is typed now can belong. The = of P(t) = 100e^(0.02t) does not: t is no random variable there.
bool Editor::takes_relation(std::size_t level, TokenKind sign) const {
    const TypedItem& around = item_around(level);
    const std::size_t at = caret_.way[2 * (level - 1)];
    const Items& outside = row_at(row_, first_levels(caret_.way, level - 1)).items;
    if (!is_chance(outside, at) || sign == TokenKind::Tilde) return false;
    if (sign != TokenKind::Equals) return true;
    const Items& items = around.rows[0].items;
    const std::span<const TypedItem> left = std::span(items).first(after_caret(level));
    if (!left.empty() && left.back().kind == TypedKind::Relation) return true;  // <=
    if (std::ranges::contains(items, TypedKind::Relation, &TypedItem::kind)) return false;
    std::string name;
    for (const TypedItem& letter : left) name += letter.typed;
    const TypedRow alone{.items = Items(left.begin(), left.end())};
    return single(alone) == Single::Name && can_be_random(name, names_);
}

// int is an integral, but it can also be the start of a name such as interest: when a line begins
// with interest =, or when the sheet has that name. Then what was typed becomes letters again, with
// the key behind them.
bool Editor::make_name_of_integral(std::string_view key, TokenKind sign) {
    if (levels() == 0) return false;
    const bool defines = sign == TokenKind::Equals || sign == TokenKind::Tilde;
    const TypedItem& integral = item_around(levels());
    if (integral.kind != TypedKind::Integral || integral.typed != "int") return false;
    std::string name = integral.typed;
    for (const TypedItem& letter : integral.rows[0].items) name += letter.typed;
    if (defines) {
        if (levels() > 1 || caret_.way[0] > 0 || name == "int") return false;
    } else {
        name += key;
        const auto starts = [&](const std::string& known) { return known.starts_with(name); };
        if (sign != TokenKind::Word || (!std::ranges::any_of(names_.variables, starts) &&
                                        !std::ranges::any_of(names_.functions, starts))) {
            return false;
        }
    }
    TypedRow line = row_;
    Place caret{.way = first_levels(caret_.way, levels() - 1),
                .at = caret_.way[caret_.way.size() - 2]};
    TypedRow& row = row_at(line, caret.way);
    if (defines) name += key;
    Items letters = read_typed(name, names_, parameter_).items;
    drop(row, caret.at, caret.at + 1);
    const std::size_t count = letters.size();
    insert(row, caret.at, std::move(letters));
    caret.at += count;
    show(std::move(line), caret);
    return true;
}

// ---- What is selected ----

std::optional<Selection> Editor::selection() const {
    if (!anchor_) return std::nullopt;
    const Place& one = *anchor_;
    const Place& other = caret_;
    std::size_t common = 0;
    while (2 * common < one.way.size() && 2 * common < other.way.size() &&
           one.way[2 * common] == other.way[2 * common] &&
           one.way[2 * common + 1] == other.way[2 * common + 1]) {
        ++common;
    }
    // An end that is inside of an item takes all of that item.
    const auto range = [&](const Place& place) {
        const bool deeper = place.way.size() > 2 * common;
        const std::size_t first = deeper ? place.way[2 * common] : place.at;
        return std::pair(first, deeper ? first + 1 : first);
    };
    const auto [first_one, last_one] = range(one);
    const auto [first_other, last_other] = range(other);
    return Selection{.way = first_levels(one.way, common),
                     .first = std::min(first_one, first_other),
                     .last = std::max(last_one, last_other)};
}

// Puts what is selected in parentheses, on top of a fraction, under a root and so on. With other
// keys it is only deleted: then this returns false.
bool Editor::type_over_selection(std::string_view key, TokenKind sign) {
    const Selection chosen = *selection();
    space_ = false;
    if (chosen.first == chosen.last) {
        anchor_.reset();
        return false;
    }
    TypedRow line = row_;
    TypedRow& row = row_at(line, chosen.way);
    Items rest = take_from(row, chosen.last);
    Items items = take_from(row, chosen.first);
    TypedItem item;
    item.space = std::exchange(items.front().space, false);
    Place caret{.way = chosen.way, .at = chosen.first + 1};
    const bool square = is_raised(key);
    switch (square ? TokenKind::Caret : sign) {
        case TokenKind::Open:
        case TokenKind::OpenBracket:
        case TokenKind::Bar:
            item.kind = sign == TokenKind::Bar    ? TypedKind::Bars
                        : sign == TokenKind::Open ? TypedKind::Parentheses
                                                  : TypedKind::Brackets;
            item.typed = key;
            item.rows = {{.items = std::move(items)}};
            break;
        case TokenKind::Root:
            item.kind = TypedKind::Root;
            item.text = key == "∛" ? "3" : "";
            item.typed = key;
            item.rows = {{.items = std::move(items)}};
            break;
        case TokenKind::Divide:
            item.kind = TypedKind::Fraction;
            item.typed = "/";
            item.open = true;
            item.rows = {{.items = std::move(items)}, {}};
            caret = {.way = inside(chosen.way, chosen.first, 1)};
            break;
        case TokenKind::Caret: {
            const TypedRow base{.items = items};
            const bool whole =
                single(base) != Single::No ||
                (items.size() == 1 && is_operand(items[0]) &&
                 items[0].kind != TypedKind::Fraction && items[0].kind != TypedKind::Power);
            if (!whole) {
                TypedItem group = group_of(std::move(items));
                items.clear();
                items.push_back(std::move(group));
            }
            items.front().space = item.space;
            const std::size_t at = chosen.first + items.size();
            insert(row, chosen.first, std::move(items));
            if (square) {
                item = power_of(key);
                caret.at = at + 1;
                break;
            }
            item = {.kind = TypedKind::Power, .typed = "^", .open = true, .rows = {{}}};
            caret = {.way = inside(chosen.way, at, 0)};
            break;
        }
        default:
            erase_selection();
            return false;
    }
    row.items.push_back(std::move(item));
    insert(row, row.items.size(), std::move(rest));
    by_hand_ = chosen.way.size() / 2;
    show(std::move(line), caret);
    return true;
}

void Editor::erase_selection() {
    const Selection chosen = *selection();
    TypedRow line = row_;
    TypedRow& row = row_at(line, chosen.way);
    drop(row, chosen.first, chosen.last);
    keep_function_apart(row, chosen.first);
    by_hand_ = chosen.way.size() / 2;
    show(std::move(line), {.way = chosen.way, .at = chosen.first});
}

std::string Editor::copy() const {
    const std::optional<Selection> chosen = selection();
    if (!chosen) return {};
    const Items& items = row_at(row_, chosen->way).items;
    return write_typed({.items = Items(items.begin() + static_cast<std::ptrdiff_t>(chosen->first),
                                       items.begin() + static_cast<std::ptrdiff_t>(chosen->last))})
        .text;
}

bool Editor::paste(std::string_view text, bool caret_behind) {
    full_ = false;
    if (anchor_ && selection()->first < selection()->last) erase_selection();
    anchor_.reset();
    stop_typing();
    TypedRow pasted = read_typed(text, names_, parameter_, false);
    if (pasted.items.empty()) return true;
    TypedRow line = row_;
    Place caret = caret_;
    TypedRow& row = row_at(line, caret.way);
    const std::size_t behind = caret.at + pasted.items.size();
    insert(row, caret.at, std::move(pasted.items));
    for (const std::size_t seam : {caret.at, behind}) {
        if (seam > 0 && seam < row.items.size()) keep_apart(row.items[seam - 1], row.items[seam]);
    }
    if (caret_behind) caret.at = behind;
    show(std::move(line), caret);
    return !full_;
}

bool Editor::put_matrix(std::size_t lines, std::size_t columns) {
    full_ = false;
    const std::size_t level = matrix_level();
    if (level == 0 && anchor_ && selection()->first < selection()->last) erase_selection();
    stop_typing();
    anchor_.reset();
    TypedRow line = row_;
    std::vector<TypedRow> boxes(lines * columns);
    Place caret;
    if (level > 0) {
        const Way way = first_levels(caret_.way, level);
        TypedItem& matrix = row_at(line, first_levels(way, level - 1)).items[way[way.size() - 2]];
        const std::size_t before = columns_of(matrix);
        for (std::size_t k = 0; k < matrix.rows.size(); ++k) {
            if (k / before >= lines || k % before >= columns) continue;
            boxes[k / before * columns + k % before] = std::move(matrix.rows[k]);
        }
        // The cursor stays in its box, unless there are empty ones to fill.
        std::size_t box = std::min(way.back() / before, lines - 1) * columns +
                          std::min(way.back() % before, columns - 1);
        const auto empty =
            std::ranges::find_if(boxes, [](const TypedRow& row) { return row.items.empty(); });
        if (!boxes[box].items.empty() && empty != boxes.end()) {
            box = static_cast<std::size_t>(empty - boxes.begin());
        }
        caret = {.way = inside(first_levels(way, level - 1), way[way.size() - 2], box),
                 .at = boxes[box].items.size()};
        matrix.text = std::to_string(columns);
        matrix.rows = std::move(boxes);
    } else {
        insert(row_at(line, caret_.way), caret_.at,
               TypedItem{.kind = TypedKind::Matrix,
                         .text = std::to_string(columns),
                         .typed = "[",
                         .rows = std::move(boxes)});
        caret = {.way = inside(caret_.way, caret_.at, 0)};
    }
    by_hand_ = caret.way.size() / 2;
    show(std::move(line), caret);
    return !full_;
}

std::pair<std::size_t, std::size_t> Editor::matrix_size() const {
    const std::size_t level = matrix_level();
    if (level == 0) return {0, 0};
    const TypedItem& matrix = item_around(level);
    return {lines_of(matrix), columns_of(matrix)};
}

bool Editor::expects_value() const {
    const TypedRow& row = caret_row();
    if (anchor_ && selection()->first < selection()->last) return true;  // it is typed over
    if (caret_.at == 0) return levels() > 0 && row.items.empty();
    switch (row.items[caret_.at - 1].kind) {
        case TypedKind::Operator:
        case TypedKind::Sign:
        case TypedKind::Relation:
        case TypedKind::Comma:
        case TypedKind::NextRow:
        case TypedKind::Upright:  // det
            return true;
        default:
            return false;
    }
}

std::optional<std::pair<std::string, std::string>> Editor::split() const {
    if (levels() > 0) return std::nullopt;
    const bool at_end = caret_.at == 0 || caret_.at == row_.items.size();
    if (!at_end && std::ranges::contains(row_.items, TypedKind::NextRow, &TypedItem::kind)) {
        return std::nullopt;
    }
    TypedRow left = row_;
    TypedRow right{.items = take_from(left, caret_.at)};
    return std::pair(write_typed(left).text, write_typed(right).text);
}

// ---- Steps to undo ----

void Editor::stop_typing() {
    closed_ = fresh_ = space_ = false;
    step_ = {};
}

// How long the number, the name or the ≤ is that the last key has gone on with, as typed_length()
// has it; 0 if the key is a sign of its own.
std::size_t Editor::length_of_typed(TokenKind sign) const {
    const Items& items = caret_row().items;
    const bool letter = sign == TokenKind::Word;
    if (caret_.at == 0) {  // the last letter of sqrt or int, which are a √ and an ∫ now
        return letter && levels() > 0 ? item_around(levels()).typed.size() : 0;
    }
    const TypedItem& last = items[caret_.at - 1];
    if (sign == TokenKind::Equals && last.kind == TypedKind::Relation) return last.typed.size();
    // Unknown is the . of .5.
    const bool part = letter || sign == TokenKind::Number || sign == TokenKind::Unknown;
    return part ? typed_length(items, start_of_item(items, caret_.at - 1), caret_.at) : 0;
}

// Which of the keys before this one were for the same number or name is only known now: ex are two
// names, and exp is one.
void Editor::count_typed(std::string_view key) {
    if (step_.kind != Step::Kind::Typed) typed_keys_.clear();
    const std::vector<Token> tokens = all_tokens(key);
    const std::string& name = tokens.front().text;  // pi for π
    typed_keys_.push_back(key == "_" ? 0 : name.empty() ? key.size() : name.size());

    const std::size_t all = length_of_typed(sign_of(key));
    std::size_t length = typed_keys_.back();
    step_ = {.kind = Step::Kind::Typed};
    while (length < all && step_.changes + 1 < typed_keys_.size()) {
        ++step_.changes;
        length += typed_keys_[typed_keys_.size() - 1 - step_.changes];
    }
}

// Before items[i] is deleted: with ⌫ and ⌦, a number or a name goes away sign by sign.
void Editor::count_deleted(const Items& items, std::size_t i, bool forward) {
    const std::size_t length = typed_length(items, i, i + 1);
    step_ = {.kind = forward ? Step::Kind::DeletedNext : Step::Kind::Deleted};
    if (last_step_.kind == step_.kind && last_step_.left > 0 && last_step_.left >= length) {
        step_.changes = last_step_.changes + 1;
        step_.left = last_step_.left - length;
    } else if (is_in_name(items[i]) || is_digit(items[i])) {
        step_.left = forward ? typed_length(items, i + 1, end_of_item(items, i))
                             : typed_length(items, start_of_item(items, i), i);
    }
}

// ---- Deleting ----

bool Editor::erase() {
    last_step_ = std::exchange(step_, {});
    closed_ = false;
    const bool fresh = std::exchange(fresh_, false);
    if (anchor_ && selection()->first < selection()->last) {
        erase_selection();
        return true;
    }
    anchor_.reset();
    if (std::exchange(space_, false)) return true;
    if (fresh && item_around(levels()).typed == "int" && caret_row().items.empty()) {
        // The t of int, which has just made an integral of the letters
        TypedRow line = row_;
        Place caret{.way = first_levels(caret_.way, levels() - 1),
                    .at = caret_.way[caret_.way.size() - 2]};
        TypedRow& row = row_at(line, caret.way);
        step_ = {.kind = Step::Kind::Deleted, .left = 2};  // i and n
        row.items[caret.at] = {.kind = TypedKind::Word, .text = "i", .typed = "i"};
        insert(row, caret.at + 1,
               TypedItem{.kind = TypedKind::Word, .text = "n", .typed = "n", .joined = true});
        caret.at += 2;
        show(std::move(line), caret);
        return true;
    }
    return erase_before(caret_);
}

// Deletes the sign before a place, as it is seen. Behind a fraction, that is the last sign in it.
bool Editor::erase_before(Place place) {
    TypedRow line = row_;
    while (place.at > 0) {
        TypedRow& row = row_at(line, place.way);
        TypedItem& item = row.items[place.at - 1];
        if (item.rows.empty()) {
            --place.at;
            if (!item.added) {  // the · of x²·3 stays as long as it is needed
                count_deleted(row.items, place.at, false);
                drop(row, place.at, place.at + 1);
                keep_function_apart(row, place.at);
            }
            show(std::move(line), place);
            return true;
        }
        const bool closing = is_group(item) && !item.open;
        const bool one_line = item.kind == TypedKind::Matrix && lines_of(item) == 1;
        item.open = true;
        const std::size_t last = row_in_order(item, item.rows.size() - 1);
        place = {.way = inside(std::move(place.way), place.at - 1, last),
                 .at = item.rows[last].items.size()};
        if (closing) {       // the ) itself
            if (one_line) {  // [[2, 1]] without its last ] is no matrix, so that stays
                put_by_hand(std::move(place));
            } else {
                show(std::move(line), place);
            }
            return true;
        }
    }
    return place.way.empty() ? false : erase_start_of(std::move(place));
}

// Deletes what is before the first sign of a row: the bar of a fraction, a ( or a √.
bool Editor::erase_start_of(Place place) {
    TypedRow line = row_;
    const std::size_t part = place.way.back();
    const std::size_t at = place.way[place.way.size() - 2];
    place.way.resize(place.way.size() - 2);
    place.at = at;
    TypedRow& row = row_at(line, place.way);
    TypedItem& item = row.items[at];
    Items left;  // of the cursor
    Items right;
    switch (item.kind) {
        case TypedKind::Fraction:
        case TypedKind::Choice:
            if (part == 0 && !item.rows[0].items.empty()) return erase_before(std::move(place));
            left = loose(std::move(item.rows[0]));
            right = loose(std::move(item.rows[1]));
            break;
        case TypedKind::Root:
            if (item.rows.size() == 2 && part == 1) {
                if (!item.rows[1].items.empty()) return erase_before(std::move(place));
                if (!item.rows[0].items.empty()) {  // root(8, □) is √8 again
                    item = {.kind = TypedKind::Root,
                            .typed = "√",
                            .space = item.space,
                            .rows = {std::move(item.rows[0])}};
                    show(std::move(line), place);
                    return true;
                }
                break;
            }
            if (item.rows.size() == 2) {
                put_by_hand(
                    {.way = inside(std::move(place.way), at, 1), .at = item.rows[1].items.size()});
                return true;
            }
            right = loose(std::move(item.rows[0]));
            break;
        case TypedKind::Power:
            right = loose(std::move(item.rows[0]));
            break;
        case TypedKind::Integral:
            if (!is_empty_integral(item)) {
                if (part == 0) {
                    put_by_hand(std::move(place));
                } else {
                    const std::size_t end = item.rows[part - 1].items.size();
                    put_by_hand({.way = inside(std::move(place.way), at, part - 1), .at = end});
                }
                return true;
            }
            break;
        case TypedKind::Matrix:
            if (erase_empty_line({.way = inside(place.way, at, part)}, false)) return true;
            if (part > 0) {
                const std::size_t end = item.rows[part - 1].items.size();
                place = {.way = inside(std::move(place.way), at, part - 1), .at = end};
            }
            put_by_hand(std::move(place));
            return true;
        default:             // parentheses and bars
            if (part > 0) {  // the comma before the cursor
                const std::size_t end = item.rows[part - 1].items.size();
                insert(item.rows[part - 1], end, std::move(item.rows[part].items));
                item.rows.erase(item.rows.begin() + static_cast<std::ptrdiff_t>(part));
                show(std::move(line),
                     {.way = inside(std::move(place.way), at, part - 1), .at = end});
                return true;
            }
            for (TypedRow& value : item.rows) {
                if (&value != &item.rows.front()) {
                    right.push_back({.kind = TypedKind::Comma, .text = ",", .typed = ","});
                }
                std::ranges::move(value.items, std::back_inserter(right));
            }
            break;
    }
    if (!left.empty())
        left.front().space = item.space;
    else if (!right.empty())
        right.front().space = item.space;
    drop(row, at, at + 1);
    const std::size_t count = right.size();
    insert(row, at, std::move(right));
    keep_function_apart(row, at + count);
    place.at += left.size();
    insert(row, at, std::move(left));
    keep_function_apart(row, place.at);
    keep_function_apart(row, at);
    show(std::move(line), place);
    return true;
}

// Takes an empty line of a matrix away, or an empty column: that of the box in which a place is,
// where ⌫ was pressed at its start, or ⌦ at its end; or for ⌦ that of the box behind it. If all of
// the matrix is empty, it goes. Returns false if nothing is empty.
bool Editor::erase_empty_line(const Place& place, bool forward) {
    TypedRow line = row_;
    Way way = place.way;
    const std::size_t part = way.back();
    const std::size_t at = way[way.size() - 2];
    way.resize(way.size() - 2);
    TypedItem& matrix = row_at(line, way).items[at];
    const std::size_t columns = columns_of(matrix);
    const std::size_t lines = lines_of(matrix);
    const auto are_empty = [&matrix](std::size_t first, std::size_t count, std::size_t step) {
        for (std::size_t k = 0; k < count; ++k) {
            if (!matrix.rows[first + k * step].items.empty()) return false;
        }
        return true;
    };
    if (are_empty(0, matrix.rows.size(), 1)) {
        drop(row_at(line, way), at, at + 1);
        show(std::move(line), {.way = std::move(way), .at = at});
        return true;
    }
    // Where the cursor is then: the same box if that is still there, or else the one before it, or
    // the one behind it if there is none before it or ⌦ was pressed.
    const auto put_into = [&](std::size_t box, bool at_end) {
        const std::size_t end = matrix.rows[box].items.size();
        show(std::move(line), {.way = inside(std::move(way), at, box), .at = at_end ? end : 0});
        return true;
    };
    for (std::size_t k = part; k < matrix.rows.size() && k <= part + (forward ? 1 : 0); ++k) {
        const std::size_t own_line = part / columns;
        const std::size_t own_column = part % columns;
        const std::size_t gone_line = k / columns;
        if (are_empty(gone_line * columns, columns, 1)) {
            const auto first =
                matrix.rows.begin() + static_cast<std::ptrdiff_t>(gone_line * columns);
            matrix.rows.erase(first, first + static_cast<std::ptrdiff_t>(columns));
            // [2, 1; without its ; is a list again.
            if (lines == 2 && matrix.open) matrix.kind = TypedKind::Brackets;
            if (gone_line != own_line) return put_into(part, true);
            const bool behind = own_line == 0 || (forward && own_line + 1 < lines);
            return put_into(own_line * columns - (behind ? 0 : 1), !behind);
        }
        const std::size_t gone = k % columns;
        if (are_empty(gone, lines, columns)) {
            for (std::size_t i = lines; i > 0; --i) {
                matrix.rows.erase(matrix.rows.begin() +
                                  static_cast<std::ptrdiff_t>((i - 1) * columns + gone));
            }
            matrix.text = std::to_string(columns - 1);
            const std::size_t start = own_line * (columns - 1);
            if (gone != own_column) return put_into(start + own_column, true);
            const bool behind = own_column == 0 || (forward && own_column + 1 < columns);
            return put_into(start + own_column - (behind ? 0 : 1), !behind);
        }
    }
    return false;
}

bool Editor::erase_next() {
    last_step_ = std::exchange(step_, {});
    closed_ = fresh_ = false;
    if (anchor_ && selection()->first < selection()->last) return erase();
    anchor_.reset();
    space_ = false;
    const TypedRow& row = caret_row();
    if (caret_.at == row.items.size()) return erase_behind_row();
    const TypedItem& next = row.items[caret_.at];
    if (next.added) {  // the · of x²·3 stays as long as it is needed
        put_by_hand({.way = caret_.way, .at = caret_.at + 1});
        return true;
    }
    if (next.rows.empty()) {
        TypedRow line = row_;
        TypedRow& changed = row_at(line, caret_.way);
        if (next.space && caret_.at > 0 && is_in_name(next) &&
            is_in_name(row.items[caret_.at - 1])) {
            changed.items[caret_.at].space = false;  // the space first, if that makes another name
            const std::string before = text_;
            const TypedRow seen = row_;
            show(line, caret_);
            const auto joined = [](const TypedRow& r) {
                return std::ranges::count_if(r.items, &TypedItem::joined);
            };
            if (joined(row_at(row_, caret_.way)) != joined(row_at(seen, caret_.way))) return true;
        }
        count_deleted(changed.items, caret_.at, true);
        drop(changed, caret_.at, caret_.at + 1);
        keep_function_apart(changed, caret_.at);
        show(std::move(line), caret_);
        return true;
    }
    Place first{.way = inside(caret_.way, caret_.at, row_in_order(next, 0))};
    const bool empty = row_at(row_, first.way).items.empty();
    if (next.kind == TypedKind::Matrix) {
        put_by_hand(std::move(first));
        return empty ? erase_behind_row() : erase_next();
    }
    if (is_group(next) || empty) return erase_start_of(std::move(first));
    put_by_hand(std::move(first));
    return erase_next();
}

// Delete at the end of a numerator, of an exponent and so on, or of the line.
bool Editor::erase_behind_row() {
    if (levels() == 0) return false;
    const TypedItem& around = item_around(levels());
    const std::size_t part = caret_.way.back();
    if (around.kind == TypedKind::Matrix) {
        if (erase_empty_line(caret_, true)) return true;
        if (part + 1 < around.rows.size()) {  // what comes next is in the next box
            Place next{.way = caret_.way};
            ++next.way.back();
            put_by_hand(std::move(next));
            return true;
        }
    }
    const bool one_line = around.kind == TypedKind::Matrix && lines_of(around) == 1;
    if ((is_two_rows(around) || is_group(around)) && !one_line) {
        if (part + 1 < around.rows.size()) {  // the bar of the fraction, or a comma
            Place next{.way = caret_.way};
            ++next.way.back();
            return erase_start_of(std::move(next));
        }
        if (is_group(around) && !around.open) {
            TypedRow line = row_;  // the ) goes, unless something is behind it
            const std::size_t group = caret_.way[caret_.way.size() - 2];
            row_at(line, first_levels(caret_.way, levels() - 1)).items[group].open = true;
            show(std::move(line), caret_);
            if (item_around(levels()).open) return true;
        }
    } else if (has_index(around) ? part == 1 : around.kind == TypedKind::Integral && part < 2) {
        Place next{.way = caret_.way};
        next.way.back() = has_index(around) ? 0 : part + 1;
        const bool empty = row_at(row_, next.way).items.empty();
        put_by_hand(std::move(next));
        return empty || erase_next();
    }
    const Place before = caret_;
    const std::size_t by_hand = by_hand_;
    leave(levels());
    by_hand_ = levels();
    find_home();
    if (erase_next()) return true;
    caret_ = before;
    by_hand_ = by_hand;
    find_home();
    return false;
}

// ---- Moving ----

std::vector<Place> Editor::places() const {
    std::vector<Place> all;
    Place place;
    visit_places(row_, place, [&](const Place& here, const TypedRow&) { all.push_back(here); });
    return all;
}

std::size_t Editor::number_of(const Place& place) const {
    const std::vector<Place> all = places();
    return static_cast<std::size_t>(std::ranges::find(all, place) - all.begin());
}

Place Editor::place(std::size_t number) const {
    const std::vector<Place> all = places();
    return all[std::min(number, all.size() - 1)];
}

bool Editor::move(bool forward, bool by_item, bool selecting) {
    stop_typing();
    if (!selecting && anchor_) {  // to an end of what was selected
        const Selection chosen = *selection();
        anchor_.reset();
        put_by_hand({.way = chosen.way, .at = forward ? chosen.last : chosen.first});
        return true;
    }
    if (selecting && !anchor_) anchor_ = caret_;
    const Items& items = caret_row().items;
    const bool ends = caret_.at == (forward ? items.size() : 0);
    if (by_item || selecting) {
        Place place = caret_;
        if (!ends && by_item) {
            place.at =
                forward ? end_of_item(items, caret_.at) : start_of_item(items, caret_.at - 1);
        } else if (!ends) {
            place.at += forward ? 1 : std::size_t(-1);
        } else if (levels() == 0) {
            return false;
        } else {
            place = {.way = first_levels(caret_.way, levels() - 1),
                     .at = caret_.way[caret_.way.size() - 2] + (forward ? 1 : 0)};
        }
        put_by_hand(std::move(place));
        return true;
    }
    const std::vector<Place> all = places();
    const auto here = std::ranges::find(all, caret_);
    if (here == (forward ? all.end() - 1 : all.begin())) return false;
    put_by_hand(forward ? *(here + 1) : *(here - 1));
    return true;
}

void Editor::move_to_end(bool forward, bool selecting) {
    stop_typing();
    if (!selecting) {
        anchor_.reset();
    } else if (!anchor_) {
        anchor_ = caret_;
    }
    const auto [first, last] = equation_around(caret_);
    Place end{.at = forward ? last : first};
    if (caret_ == end) end.at = forward ? row_.items.size() : 0;
    put_by_hand(std::move(end));
}

bool Editor::move_to_box(bool forward) {
    stop_typing();
    std::vector<Place> all = places();
    if (!forward) std::ranges::reverse(all);
    const auto here = std::ranges::find(all, caret_);
    const auto box = std::find_if(here + 1, all.end(), [this](const Place& place) {
        if (!place.way.empty()) return row_at(row_, place.way).items.empty();
        const auto [first, last] = equation_around(place);
        return first == last && !row_.items.empty();
    });
    const std::optional<Place> next = box == all.end() ? std::nullopt : std::optional(*box);
    if (matrix_level() > 0 && move_in_matrix(forward, next)) return true;
    if (const std::optional<Selection> number = next_number(forward)) {
        // An empty box in the number that the cursor is in comes first.
        const std::size_t size = number->way.size();
        const bool in_this =
            box != all.end() && caret_.way.size() > size && box->way.size() > size &&
            std::equal(box->way.begin(), box->way.begin() + static_cast<std::ptrdiff_t>(size) + 1,
                       caret_.way.begin());
        if (!in_this) {
            select_items(*number);
            return true;
        }
    }
    if (std::optional<Way> end = other_end(forward)) {
        // An empty box in one of the two ends comes first.
        const std::size_t part = end->size() - 1;
        const bool in_ends = box != all.end() && box->way.size() > part && box->way[part] < 2 &&
                             std::equal(end->begin(), end->end() - 1, box->way.begin());
        if (!in_ends) {
            select_row(std::move(*end));
            return true;
        }
    }
    if (box == all.end()) {
        // Into the next matrix, whose boxes are all filled
        const auto inner = std::find_if(here + 1, all.end(), [this](const Place& place) {
            if (place.way.empty()) return false;
            const Way way(place.way.begin(), place.way.end() - 2);
            return row_at(row_, way).items[place.way[place.way.size() - 2]].kind ==
                   TypedKind::Matrix;
        });
        if (inner == all.end()) return false;
        select_row(inner->way);
        return true;
    }
    anchor_.reset();
    put_by_hand(*box);
    return true;
}

bool Editor::select_lower_end() {
    const auto integral = std::ranges::find(row_.items, TypedKind::Integral, &TypedItem::kind);
    if (integral == row_.items.end()) return false;
    select_row({static_cast<std::size_t>(integral - row_.items.begin()), 0});
    return true;
}

std::size_t Editor::matrix_level() const {
    std::size_t level = levels();
    while (level > 0 && item_around(level).kind != TypedKind::Matrix) --level;
    return level;
}

// Tab in a matrix: to the next box, and from the last one to what is behind the matrix. `box` is
// the next empty one of the whole line.
bool Editor::move_in_matrix(bool forward, const std::optional<Place>& box) {
    const std::size_t level = matrix_level();
    Way way = first_levels(caret_.way, level);
    for (std::size_t inner = levels(); inner > level; --inner) {
        if (item_around(inner).kind == TypedKind::Integral && other_end(forward)) return false;
    }
    const auto is_in = [&box](const Way& outside) {
        return box && box->way.size() > outside.size() &&
               std::equal(outside.begin(), outside.end(), box->way.begin());
    };
    if (is_in(way)) return false;  // it is in the same box, as the denominator of 1/ is
    const std::size_t boxes = item_around(level).rows.size();
    if (forward ? way.back() + 1 < boxes : way.back() > 0) {
        way.back() += forward ? 1 : std::size_t(-1);
        select_row(std::move(way));
        return true;
    }
    if (box) return false;
    const std::size_t at = way[way.size() - 2];
    put_caret({.way = first_levels(way, level - 1), .at = forward ? at + 1 : at});
    return true;
}

// The upper end of the innermost integral whose lower end the cursor is in, or the other way round.
std::optional<Way> Editor::other_end(bool upper) const {
    for (std::size_t level = levels(); level > 0; --level) {
        Way way = first_levels(caret_.way, level);
        if (item_around(level).kind != TypedKind::Integral || way.back() != (upper ? 0 : 1)) {
            continue;
        }
        way.back() = upper ? 1 : 0;
        return way;
    }
    return std::nullopt;
}

// The numbers that a distribution and a P( ) in the line are about: 100 and 15 in X ~ N(100, 15),
// and 85 and 115 in P(85 < X < 115). And the width of the bars in histogram(v, 5).
std::vector<Selection> Editor::numbers() const {
    std::vector<Selection> all;
    Place place;
    visit_places(row_, place, [&](const Place& here, const TypedRow& row) {
        if (here.at == row.items.size() || row.items[here.at].kind != TypedKind::Parentheses)
            return;
        const TypedItem& group = row.items[here.at];
        if (here.way.empty() && is_distribution(row.items, here.at)) {
            for (std::size_t r = 0; r < group.rows.size(); ++r) {
                all.push_back({inside(here.way, here.at, r), 0, group.rows[r].items.size()});
            }
        }
        if (has_width(row.items, here.at)) {
            const std::size_t last = group.rows.size() - 1;
            all.push_back({inside(here.way, here.at, last), 0, group.rows[last].items.size()});
        }
        if (!is_chance(row.items, here.at)) return;
        const Items& items = group.rows[0].items;
        for (std::size_t first = 0; first <= items.size();) {
            std::size_t last = first;
            while (last < items.size() && items[last].kind != TypedKind::Relation) ++last;
            std::string name;
            for (std::size_t i = first; i < last; ++i) name += items[i].typed;
            if (!can_be_random(name, names_)) {
                all.push_back({inside(here.way, here.at, 0), first, last});
            }
            first = last + 1;
        }
    });
    return all;
}

// Whether items[at] are the parentheses of N(100, 15) in a line X ~ N(100, 15), or those of a P( )
// with a random variable in it, or of a histogram whose bars have a width.
bool Editor::is_distribution(const Items& items, std::size_t at) const {
    if (at == 0) return false;
    const std::size_t name = start_of_item(items, at - 1);
    return name > 0 && items[name - 1].kind == TypedKind::Relation && items[name - 1].text == "∼" &&
           is_in_name(items[name]);
}
bool Editor::is_chance(const Items& items, std::size_t at) const {
    if (at == 0 || items[at].kind != TypedKind::Parentheses || items[at].rows.size() != 1) {
        return false;
    }
    std::string name;
    for (std::size_t i = start_of_item(items, at - 1); i < at; ++i) name += items[i].typed;
    return (name == "P" || name == "Pr" || name == "p") && !names_.functions.contains(name);
}
bool Editor::has_width(const Items& items, std::size_t at) const {
    if (at == 0 || items[at].kind != TypedKind::Parentheses || items[at].rows.size() < 2) {
        return false;
    }
    std::string name;
    for (std::size_t i = start_of_item(items, at - 1); i < at; ++i) name += items[i].typed;
    const Items& last = items[at].rows.back().items;
    return name == "histogram" && !names_.functions.contains(name) && !last.empty() &&
           last[0].kind == TypedKind::Digit;
}

std::optional<Selection> Editor::next_number(bool forward) const {
    const std::vector<Selection> all = numbers();
    const std::optional<Selection> chosen = selection();
    const auto is_in = [this, &chosen](const Selection& number) {
        if (chosen) {
            return chosen->way == number.way && chosen->first >= number.first &&
                   chosen->last <= number.last;
        }
        return caret_.way.size() >= number.way.size() &&
               std::equal(number.way.begin(), number.way.end(), caret_.way.begin()) &&
               after_caret(number.way.size() / 2) >= number.first &&
               after_caret(number.way.size() / 2) <= number.last;
    };
    const auto here = std::ranges::find_if(all, is_in);
    if (here == all.end() || (forward ? here + 1 == all.end() : here == all.begin())) {
        return std::nullopt;
    }
    return forward ? *(here + 1) : *(here - 1);
}

bool Editor::select_number(bool first) {
    const std::vector<Selection> all = numbers();
    if (all.empty()) return false;
    select_items(first ? all.front() : all.back());
    return true;
}

void Editor::select_items(const Selection& items) {
    if (items.first == items.last) return put_caret({.way = items.way, .at = items.first});
    select({.way = items.way, .at = items.first}, {.way = items.way, .at = items.last});
}

std::optional<Place> Editor::row_beside(bool above) const {
    for (std::size_t level = levels(); level > 0; --level) {
        const TypedItem& around = item_around(level);
        Way way = first_levels(caret_.way, level);
        if (around.kind == TypedKind::Matrix) {
            const std::size_t columns = columns_of(around);
            if (above ? way.back() < columns : way.back() + columns >= around.rows.size()) continue;
            way.back() += above ? std::size_t(0) - columns : columns;
            return Place{.way = std::move(way)};
        }
        // A fraction has its upper row first, an integral its lower one.
        const bool fraction = is_two_rows(around);
        if (!fraction && around.kind != TypedKind::Integral) continue;
        const std::size_t from = above == fraction ? 1 : 0;
        if (way.back() != from) continue;
        way.back() = 1 - from;
        return Place{.way = std::move(way)};
    }
    const auto [first, last] = equation_around(caret_);
    if (above) {
        if (first == 0) return std::nullopt;
        return Place{.at = equation_around({.at = first - 1}).first};
    }
    if (last == row_.items.size()) return std::nullopt;
    return Place{.at = last + 1};
}

void Editor::put_caret(const Place& place) {
    stop_typing();
    anchor_.reset();
    put_by_hand(place);
}

void Editor::select(const Place& from, const Place& to) {
    stop_typing();
    anchor_ = from;
    put_by_hand(to);
}

void Editor::select_row(Way way) {
    const std::size_t end = row_at(row_, way).items.size();
    if (end == 0) return put_caret({.way = std::move(way)});
    const Place start{.way = way};
    select(start, {.way = std::move(way), .at = end});
}

void Editor::select_word(const Place& place) {
    const Items& items = row_at(row_, place.way).items;
    if (items.empty()) return put_caret(place);
    const std::size_t i = std::min(place.at, items.size() - 1);
    select({.way = place.way, .at = start_of_item(items, i)},
           {.way = place.way, .at = end_of_item(items, i)});
}

void Editor::select_all() { select({}, {.at = row_.items.size()}); }

// ---- Leaving the line ----

namespace {

// Closes all parentheses and brackets that nobody has closed. Around all of a denominator, an
// exponent or a root, parentheses are not shown any more. Returns whether there were any.
bool close_all(TypedRow& row) {
    bool found = false;
    for (TypedItem& item : row.items) {
        if (is_group(item) && item.open) {
            item.open = false;
            found = true;
        }
        for (std::size_t r = 0; r < item.rows.size(); ++r) {
            TypedRow& part = item.rows[r];
            const bool whole = can_leave(item, r) && part.items.size() == 1 &&
                               part.items[0].kind == TypedKind::Parentheses && part.items[0].open &&
                               part.items[0].rows.size() == 1;
            found = close_all(part) || found;
            if (whole) {
                Items items = std::move(part.items[0].rows[0].items);
                part.items = std::move(items);
            }
        }
    }
    return found;
}

}  // namespace

void Editor::finish() {
    stop_typing();
    anchor_.reset();
    TypedRow line = row_;
    const std::size_t end = line.items.size();
    if (close_all(line)) show(std::move(line), {.at = end});
}

}  // namespace calc::sheet
