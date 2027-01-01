// The text of a formula that is typed (typed.hpp).
//
// A row is written so that it reads back as the same row, whatever is next to it: a denominator, an
// exponent or what is under a root is in parentheses unless it is one number or one name, and then
// a space keeps it apart from a letter after it, as in x^2 y. So a change in one place never moves
// anything in another place.
#include <algorithm>
#include <charconv>
#include <cstddef>
#include <iterator>
#include <ranges>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "calc/sheet/typed.hpp"
#include "typed_rows.hpp"

namespace calc::sheet {
namespace {

using Items = std::vector<TypedItem>;

bool has_caret(const TypedRow& row) {
    return std::ranges::any_of(row.items, [](const TypedItem& item) {
        return is_caret(item) || std::ranges::any_of(item.rows, has_caret);
    });
}

// The item before or after items[i], or null. The caret does not count.
const TypedItem* before(const Items& items, std::size_t i) {
    while (i-- > 0) {
        if (!is_caret(items[i])) return &items[i];
    }
    return nullptr;
}
const TypedItem* after(const Items& items, std::size_t i) {
    while (++i < items.size()) {
        if (!is_caret(items[i])) return &items[i];
    }
    return nullptr;
}

// Whether what comes next is raised, or belongs to all of what is before it: ² and °.
bool takes_what_is_before(const TypedItem* item) {
    return item != nullptr && (item->kind == TypedKind::Power || item->kind == TypedKind::Mark);
}

bool is_from_0_to_9(std::string_view text) {
    return text.size() == 1 && text[0] >= '0' && text[0] <= '9';
}

// −1, as an exponent: the row without its minus is a number.
bool is_negative_number(const TypedRow& row) {
    TypedRow rest;
    bool minus = false;
    for (const TypedItem& item : row.items) {
        if (is_caret(item)) continue;
        if (!minus) {
            if (item.kind != TypedKind::Sign || item.typed != "-") return false;
            minus = true;
        } else {
            if (!is_digit(item)) return false;
            rest.items.push_back(item);
        }
    }
    return single(rest) == Single::Number;
}

// Whether a / after items[i] would take only it as its numerator, and nothing before it.
bool starts_term(const Items& items, std::size_t i) {
    std::span<const TypedItem> left = std::span(items).first(i);
    bool signs = false;
    while (!left.empty() && (is_caret(left.back()) || left.back().kind == TypedKind::Sign)) {
        signs = signs || !is_caret(left.back());
        left = left.first(left.size() - 1);
    }
    if (signs) return !ends_with_builtin(left);  // −x/2 is −(x/2), but sin −x/2 is (sin −x)/2
    if (left.empty()) return true;
    const TypedItem& previous = left.back();
    if (previous.kind == TypedKind::Operator) return previous.typed != "*";
    return previous.kind == TypedKind::Relation || previous.kind == TypedKind::Comma ||
           previous.kind == TypedKind::NextRow || previous.kind == TypedKind::Dots ||
           (previous.kind == TypedKind::Wrong && (previous.text == ")" || previous.text == "]"));
}

// Whether spaces have to keep the names around items[i] apart. θ and π are typed as words, and
// theta qr is not the name thetaqr; and four letters together, as in axby, are read as one name.
bool must_be_apart(const Items& items, std::size_t i) {
    std::size_t first = i;
    for (std::size_t k = i; k-- > 0 && (is_caret(items[k]) || is_in_name(items[k]));) {
        first = k;
        if (items[k].space || items[k].whole) break;
    }
    std::size_t letters = 0;
    bool only_letters = true;
    for (std::size_t k = first; k < items.size(); ++k) {
        const TypedItem& item = items[k];
        if (is_caret(item)) continue;
        if (!is_in_name(item) || (k > i && (item.space || item.whole))) break;
        if (item.kind == TypedKind::Letter && item.typed != item.text) return true;  // θ
        only_letters = only_letters && (item.kind == TypedKind::Letter ||
                                        (item.kind == TypedKind::Lowered && item.text != "_"));
        letters += item.kind == TypedKind::Letter;
    }
    return only_letters && letters >= 4;
}

// Whether items[i] is the fraction of 2 1/2, typed with a space. That is not a product: it is
// wrong, and the message says how to write it.
bool is_mixed_number(const Items& items, std::size_t i) {
    const TypedItem* const previous = before(items, i);
    return items[i].space && previous != nullptr && is_digit(*previous) &&
           single(items[i].rows[0]) == Single::Number;
}

enum class WriteFor {
    Reading,  // all of it, as it is shown and saved
    Letters,  // all of it, without spaces between names
    Typing,   // up to the caret, with what the caret is in left open
    AsTyped   // the same, without the spaces that nobody typed behind a part
};

class Writer {
  public:
    explicit Writer(WriteFor purpose)
        : typing_(purpose == WriteFor::Typing || purpose == WriteFor::AsTyped),
          as_typed_(purpose == WriteFor::AsTyped),
          names_apart_(purpose == WriteFor::Reading) {}

    TypedText take(const TypedRow& row) {
        write(row);
        if (!at_caret_) text_.caret = text_.text.size();
        return std::move(text_);
    }

  private:
    void put(std::string_view text) {
        text_.text += text;
        open_end_ = false;
    }

    // A space that nobody typed.
    void put_space() {
        text_.added.spaces.push_back(text_.text.size());
        put(" ");
    }

    // Whether the caret is reached and nothing more is to be written.
    bool stopped() const { return typing_ && at_caret_; }

    void write(const TypedRow& row) {
        for (std::size_t i = 0; i < row.items.size() && !stopped(); ++i) {
            const TypedItem& item = row.items[i];
            if (is_caret(item)) {
                text_.caret = text_.text.size();
                at_caret_ = true;
                const TypedItem* const last = before(row.items, i);
                if (typing_ && (open_end_ || (last != nullptr && is_open_part(*last)))) put_space();
                continue;
            }
            const TypedItem* const previous = before(row.items, i);
            if (previous != nullptr) {
                if (needs_space(row.items, i, *previous)) {
                    if (open_end_ && item.right_behind) {
                        text_.added.spaces_right_behind.push_back(text_.text.size());
                    }
                    put_space();
                } else if (item.space) {
                    put(" ");
                }
            }
            if (item.whole) text_.added.wholes.push_back(text_.text.size());
            write_item(row.items, i);
        }
    }

    // Whether there has to be a space before items[i], also if the user has not typed one.
    bool needs_space(const Items& items, std::size_t i, const TypedItem& previous) const {
        const TypedItem& item = items[i];
        if (as_typed_ && item.right_behind) return false;  // x^ra
        const bool never_in_part =
            item.kind == TypedKind::Mark ||
            (item.kind == TypedKind::Parentheses && previous.kind == TypedKind::Power);  // sin^2(x)
        if (open_end_ && is_operand(item) && !never_in_part) return true;
        // x^(2y)[3] is not the third one of 2y, and 1....5 is not 1, … and 5
        if (item.kind == TypedKind::Brackets && ends_with_part(previous)) return true;
        if (item.kind == TypedKind::Matrix && lines_of(item) == 1) {  // not the index of A[[2, 1]]
            return ends_with_part(previous) || is_in_name(previous) || is_group(previous);
        }
        if (item.kind == TypedKind::Dots && previous.text == ".") return true;
        if (is_open_part(previous) && !item.right_behind && is_in_name(item)) return true;
        if (previous.typed == "*" && item.typed == "*") return true;  // ** is ^
        // While a line is typed, `wholes` says where such a name begins.
        const bool apart = item.whole ? !typing_ : names_apart_ && !item.joined;
        if (is_digit(previous)) {
            return apart && !item.space && is_in_name(item) && looks_like_exponent(items, i);
        }
        if (!is_in_name(previous)) return false;
        if (is_in_name(item)) {
            return apart && !item.space && (item.whole || must_be_apart(items, i));
        }
        switch (item.kind) {  // these start with a word: a sqrt(2) is not asqrt(2)
            case TypedKind::Root:
            case TypedKind::Choice:
            case TypedKind::Integral:
                return !as_typed_ && item.typed.size() > 1 && item.typed[0] >= 'a' &&
                       item.typed[0] <= 'z';
            case TypedKind::Bars:
                return !as_typed_;
            default:
                return false;
        }
    }

    // Whether the text of an item can end with a denominator, an exponent or a root.
    static bool ends_with_part(const TypedItem& item) {
        return item.kind == TypedKind::Fraction || item.kind == TypedKind::Power ||
               item.kind == TypedKind::Root;
    }

    // Whether items[i] is an e that would make one number with a number before it: 2 e-3 is 2 times
    // e, minus 3.
    static bool looks_like_exponent(const Items& items, std::size_t i) {
        if (items[i].typed != "e" && items[i].typed != "E") return false;
        const TypedItem* next = after(items, i);
        if (next != nullptr && next->kind == TypedKind::Operator && !next->space &&
            next->typed != "*") {
            next = after(items, static_cast<std::size_t>(next - items.data()));
        }
        return next != nullptr && !next->space && next->rows.empty() && is_from_0_to_9(next->text);
    }

    void write_item(const Items& items, std::size_t i) {
        const TypedItem& item = items[i];
        switch (item.kind) {
            case TypedKind::Fraction:
                return write_fraction(items, i);
            case TypedKind::Power:
                put("^");
                return write_part(item.rows[0], items, i, is_negative_number(item.rows[0]));
            case TypedKind::Root:
                return write_root(items, i);
            case TypedKind::Choice:
                return write_choice(items, i);
            case TypedKind::Parentheses:
                put("(");
                return write_group(item, item.open);
            case TypedKind::Brackets:
                put("[");
                return write_group(item, item.open);
            case TypedKind::Matrix:
                return write_matrix(item);
            case TypedKind::Bars:
                put("abs(");
                return write_group(item, item.open);
            case TypedKind::Integral:
                return write_integral(item);
            case TypedKind::Lowered:
                if (starts_lowered_letters(items, i)) put("_");
                return put(item.typed);
            case TypedKind::Operator:
                if (item.added) text_.added.dots.push_back(text_.text.size());
                return put(item.typed);
            default:
                return put(item.typed);
        }
    }

    // Whether a _ is needed before items[i]: for v_max, but not for v0.
    static bool starts_lowered_letters(const Items& items, std::size_t i) {
        const TypedItem* const previous = before(items, i);
        if (previous != nullptr && previous->kind == TypedKind::Lowered) return false;
        const auto is_lowered = [](const TypedItem* item) {
            return item != nullptr && item->kind == TypedKind::Lowered;
        };
        if (items[i].text == "_") return is_lowered(after(items, i));  // v_ is not finished
        for (const TypedItem* item = &items[i]; is_lowered(item);
             item = after(items, static_cast<std::size_t>(item - items.data()))) {
            if (!is_from_0_to_9(item->text)) return true;
        }
        return false;
    }

    // `added` says that nobody typed the parentheses.
    void write_in_parentheses(const TypedRow& row, bool added = false) {
        if (added) text_.added.around.push_back(text_.text.size());
        put("(");
        write_part_of(row, false);
        if (!stopped()) put(")");
    }

    // Whether what was typed after items[i] is to be written right behind it: x^y^ra, and not
    // x^(y^r)a.
    bool goes_on(const Items& items, std::size_t i) const {
        const TypedItem* const next = after(items, i);
        return as_typed_ && items[i].open && (next != nullptr ? next->right_behind : goes_on_);
    }

    // `goes_on` says that what is after the item with this row is to be written right behind it.
    void write_part_of(const TypedRow& row, bool goes_on) {
        const bool outside = std::exchange(goes_on_, goes_on);
        write(row);
        goes_on_ = outside;
    }

    // A denominator, an exponent, or what is under a √: items[i] is what it is a part of. `bare`
    // says that it needs no parentheses anyway.
    void write_part(const TypedRow& row, const Items& items, std::size_t i, bool bare) {
        if (typing_ && has_caret(row)) return write(row);  // and nothing is after it
        const TypedItem* const next = after(items, i);
        const Single one = single(row);
        const bool going_on = goes_on(items, i);
        bare = bare || going_on || one != Single::No;
        // x^2^3 is x^(2^3), and 1/a(2) can be 1 over a of 2
        if (takes_what_is_before(next)) bare = false;
        if (one == Single::Name && next != nullptr &&
            (next->kind == TypedKind::Parentheses || next->kind == TypedKind::Fraction ||
             next->typed == "_")) {
            bare = false;
        }
        if (!bare) return write_in_parentheses(row, items[i].open);
        write_part_of(row, going_on);
        open_end_ = true;
    }

    void write_fraction(const Items& items, std::size_t i) {
        const TypedItem& item = items[i];
        const bool wrap =
            takes_what_is_before(after(items, i)) ||
            (!goes_on(items, i) && !starts_term(items, i) && !is_mixed_number(items, i));
        if (wrap && item.open) text_.added.around.push_back(text_.text.size());
        if (wrap) put("(");
        if (is_one_term(item.rows[0]) || item.rows[0].after_result) {
            write_part_of(item.rows[0], false);
        } else {
            write_in_parentheses(item.rows[0]);
        }
        if (stopped()) return;
        put("/");
        write_part(item.rows[1], items, i, false);
        if (wrap && !stopped()) put(")");
    }

    void write_root(const Items& items, std::size_t i) {
        const TypedItem& item = items[i];
        if (item.rows.size() == 2) {  // root(8, 3)
            put("root(");
            return write_group(item, false);
        }
        put(item.typed);
        const bool word = item.typed.size() > 1 && item.typed[0] >= 'a' && item.typed[0] <= 'z';
        if (typing_ && has_caret(item.rows[0])) {
            if (word) put(" ");
            return write(item.rows[0]);
        }
        // √x^2 is √(x²), so (√x)² is √(x)^2.
        const bool raised = takes_what_is_before(after(items, i)) ||
                            (typing_ && i + 1 < items.size() && is_caret(items[i + 1]));
        if ((word && !goes_on(items, i)) || raised) {
            return write_in_parentheses(item.rows[0], item.open);
        }
        if (word) put(" ");
        write_part(item.rows[0], items, i, false);
    }

    // nCr(10,3). But while the 3 is typed, 10 nCr 3, so that what is typed next can still belong to
    // it.
    void write_choice(const Items& items, std::size_t i) {
        const TypedItem& item = items[i];
        const std::string_view name = item.text == "C" ? "nCr" : "nPr";
        const bool call = is_open_call(item);
        const bool in_lower = typing_ && has_caret(item.rows[1]);
        if (call || (!in_lower && !goes_on(items, i))) {
            put(name);
            if (item.open && !call) text_.added.around.push_back(text_.text.size());
            put("(");
            return write_group(item, call);
        }
        if (single(item.rows[0]) != Single::No) {
            write_part_of(item.rows[0], false);
        } else {
            write_in_parentheses(item.rows[0]);
        }
        put(" ");
        put(name);
        if (in_lower) {
            const bool empty = item.rows[1].items.size() == 1;  // only the caret
            if (!empty || !as_typed_) put(" ");
            return write(item.rows[1]);
        }
        put(" ");
        write_part_of(item.rows[1], true);
        open_end_ = true;
    }

    // The rows of a group with commas between them, and the ) or ]. `added` says that nobody typed
    // that.
    void write_group(const TypedItem& group, bool added) {
        for (std::size_t k = 0; k < group.rows.size(); ++k) {
            if (k > 0) put(",");
            write_part_of(group.rows[k], false);
            if (stopped()) return;
        }
        if (added) text_.added.closing.push_back(text_.text.size());
        put(group.kind == TypedKind::Brackets ? "]" : ")");
    }

    // [2,1;1,-1]. But [2,1] is a list, so a matrix with one line is [[2,1]].
    void write_matrix(const TypedItem& item) {
        const std::size_t columns = columns_of(item);
        const bool one_line = lines_of(item) == 1;
        put(one_line ? "[[" : "[");
        for (std::size_t k = 0; k < item.rows.size(); ++k) {
            if (k > 0) put(k % columns == 0 ? ";" : ",");
            write_part_of(item.rows[k], false);
            if (stopped()) return;
        }
        if (one_line) put("]");
        if (item.open) text_.added.closing.push_back(text_.text.size());
        put("]");
    }

    void write_integral(const TypedItem& item) {
        put(item.typed);
        put("(");
        for (const std::size_t k : {2UZ, 0UZ, 1UZ}) {  // what is integrated, then the ends
            write_part_of(item.rows[k], false);
            if (stopped()) return;
            put(k == 1 ? ")" : ",");
        }
    }

    TypedText text_;
    bool typing_;
    bool as_typed_;
    bool names_apart_;
    bool at_caret_ = false;
    // The text ends with a denominator, an exponent or a root without parentheses, to which what
    // is written next could belong.
    bool open_end_ = false;
    bool goes_on_ = false;  // for the last item of the row that is written: see goes_on()
};

// Whether a · has to be between two things, because without it they would look like something else:
// x²3, x2 (which is x₂), 2½ (which is 5/2) and x₁₀P₃.
bool needs_dot(const Items& items, const TypedItem& previous, const TypedItem& next) {
    if (next.kind == TypedKind::Choice && next.text == "P") {
        return is_digit(previous) || (is_in_name(previous) && previous.kind != TypedKind::Upright);
    }
    if (next.kind == TypedKind::Fraction) {
        return is_digit(previous) &&
               !(next.space && single(next.rows[0]) == Single::Number);  // 2 1/2, as it is typed
    }
    if (!is_digit(next) || next.space) return false;
    switch (previous.kind) {
        case TypedKind::Letter:
        case TypedKind::Word:
        case TypedKind::Lowered:
        case TypedKind::Mark:
        case TypedKind::Fraction:
        case TypedKind::Root:
        case TypedKind::Choice:
        case TypedKind::Integral:
            return true;
        case TypedKind::Power:  // but sin^2 3 is sin²(3)
        case TypedKind::Upright:
            return !ends_with_builtin(
                std::span(items).first(static_cast<std::size_t>(&previous - items.data()) + 1));
        default:
            return false;
    }
}

}  // namespace

bool is_in_name(const TypedItem& item) {
    switch (item.kind) {
        case TypedKind::Letter:
        case TypedKind::Word:
        case TypedKind::Upright:
        case TypedKind::Lowered:
        case TypedKind::Differential:
            return true;
        default:
            return false;
    }
}

bool is_group(const TypedItem& item) {
    return item.kind == TypedKind::Parentheses || item.kind == TypedKind::Brackets ||
           item.kind == TypedKind::Matrix || item.kind == TypedKind::Bars;
}

std::size_t columns_of(const TypedItem& matrix) {
    std::size_t columns = 1;
    std::from_chars(matrix.text.data(), matrix.text.data() + matrix.text.size(), columns);
    return columns;
}
std::size_t lines_of(const TypedItem& matrix) { return matrix.rows.size() / columns_of(matrix); }

void make_matrix(TypedItem& group, std::vector<std::vector<TypedRow>> lines) {
    const std::size_t columns =
        std::ranges::max(lines | std::views::transform(&std::vector<TypedRow>::size));
    group.kind = TypedKind::Matrix;
    group.text = std::to_string(columns);
    group.rows.clear();
    for (std::vector<TypedRow>& line : lines) {
        const std::size_t end = line.back().to;
        line.resize(columns, TypedRow{.from = end, .to = end});
        std::ranges::move(line, std::back_inserter(group.rows));
    }
}

bool is_open_part(const TypedItem& item) {
    return item.open && !is_open_call(item) &&
           (item.kind == TypedKind::Fraction || item.kind == TypedKind::Power ||
            item.kind == TypedKind::Root || item.kind == TypedKind::Choice);
}

bool is_open_call(const TypedItem& item) {
    return item.kind == TypedKind::Choice && item.typed.ends_with('(');
}

bool is_operand(const TypedItem& item) {
    switch (item.kind) {
        case TypedKind::Operator:
        case TypedKind::Sign:
        case TypedKind::Relation:
        case TypedKind::Comma:
        case TypedKind::NextRow:
        case TypedKind::Dots:
        case TypedKind::Wrong:
            return false;
        default:
            return true;
    }
}

bool is_one_term(const TypedRow& row) {
    const TypedItem* only = nullptr;
    std::size_t count = 0;
    for (const TypedItem& item : row.items) {
        if (is_caret(item)) continue;
        if (!is_operand(item) && !(item.kind == TypedKind::Operator && item.typed == "*")) {
            return false;
        }
        only = &item;
        ++count;
    }
    return count > 1 ||
           (count == 1 && only->kind != TypedKind::Parentheses && only->kind != TypedKind::Power);
}

Single single(const TypedRow& row) {
    const TypedItem* first = nullptr;
    for (const TypedItem& item : row.items) {
        if (is_caret(item)) continue;
        if (first == nullptr) {
            if (!is_digit(item) && item.kind != TypedKind::Letter && item.kind != TypedKind::Word) {
                return Single::No;
            }
            first = &item;
        } else if (item.space ||
                   (is_digit(*first) ? !is_digit(item) : !item.joined || !is_in_name(item))) {
            return Single::No;
        }
    }
    return first == nullptr ? Single::No : is_digit(*first) ? Single::Number : Single::Name;
}

bool ends_with_builtin(std::span<const TypedItem> items) {
    const auto drop_carets = [&] {
        while (!items.empty() && is_caret(items.back())) items = items.first(items.size() - 1);
    };
    drop_carets();
    if (!items.empty() && items.back().kind == TypedKind::Power) {
        items = items.first(items.size() - 1);
        drop_carets();
    }
    if (items.empty() || items.back().kind != TypedKind::Upright) return false;
    const std::size_t size = items.size();
    const bool is_ans = size >= 3 && items[size - 1].text == "s" && items[size - 2].text == "n" &&
                        items[size - 3].text == "A";
    return !is_ans;
}

TypedText write_typed(const TypedRow& row) { return Writer(WriteFor::Reading).take(row); }

TypedText write_letters_together(const TypedRow& row) {
    return Writer(WriteFor::Letters).take(row);
}

TypedText write_before_caret(const TypedRow& row, bool as_typed) {
    return Writer(as_typed ? WriteFor::AsTyped : WriteFor::Typing).take(row);
}

void tidy(TypedRow& row) {
    Items items;
    for (TypedItem& item : row.items) {
        for (TypedRow& inside : item.rows) tidy(inside);
        const TypedItem* const previous = before(items, items.size());
        const bool after_name = previous != nullptr && is_in_name(*previous);
        if (item.kind == TypedKind::Lowered && !after_name) {  // its letter is gone
            if (item.text == "_") continue;
            item.kind = is_from_0_to_9(item.text) ? TypedKind::Digit : TypedKind::Word;
        }
        if (item.joined &&
            !(is_digit(item) ? previous != nullptr && is_digit(*previous) : after_name)) {
            item.joined = false;
        }
        items.push_back(std::move(item));
    }

    row.items.clear();
    for (std::size_t i = 0; i < items.size(); ++i) {
        const TypedItem* const next = after(items, i);
        if (next != nullptr && is_group(items[i])) items[i].open = false;
        const TypedItem* const previous = before(row.items, row.items.size());
        TypedItem& item = items[i];
        if (item.kind == TypedKind::Operator && item.added) {
            const bool between = previous != nullptr && is_operand(*previous) && next != nullptr;
            const bool keeps_numbers_apart =
                between &&
                (is_digit(*next) || (next->kind == TypedKind::Fraction && is_digit(*previous)) ||
                 (next->kind == TypedKind::Choice && needs_dot(row.items, *previous, *next)));
            if (!keeps_numbers_apart) continue;
        } else if (previous != nullptr && !is_caret(item) &&
                   needs_dot(row.items, *previous, item)) {
            row.items.push_back(
                {.kind = TypedKind::Operator, .text = "·", .typed = "*", .added = true});
        }
        if (item.kind == TypedKind::Fraction && takes_what_is_before(next)) {
            TypedItem group{.kind = TypedKind::Parentheses, .typed = "("};
            group.space = std::exchange(item.space, false);
            group.rows.emplace_back();
            group.rows[0].items.push_back(std::move(item));
            item = std::move(group);
        }
        row.items.push_back(std::move(item));
    }
}

}  // namespace calc::sheet
