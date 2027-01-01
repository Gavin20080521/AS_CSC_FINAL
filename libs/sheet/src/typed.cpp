#include "calc/sheet/typed.hpp"

#include <algorithm>
#include <exception>
#include <iterator>
#include <ranges>
#include <span>
#include <utility>

#include "calc/expr/limits.hpp"
#include "calc/expr/utf8.hpp"
#include "names.hpp"
#include "symbols.hpp"
#include "system_text.hpp"
#include "typed_rows.hpp"

namespace calc::sheet {
namespace {

using expr::Builtin;

bool is_lone(const TypedRow& row, TypedKind kind) {
    return row.items.size() == 1 && row.items[0].kind == kind;
}

// Parentheses around all of a numerator, a denominator, an exponent or what is under a root: they
// only say how far it goes, so once they are complete they are not shown.
bool only_say_where(const TypedItem& group) {
    return group.kind == TypedKind::Parentheses && !group.open && group.rows.size() == 1;
}

// Puts the symbols of a line into rows. Fractions, exponents and roots go as far as symbols.cpp
// says, so they are those that the parser (reader.cpp) calculates with.
class RowReader {
  public:
    // `y` says whether a line of the sheet says what y is (Names).
    RowReader(std::span<const Symbol> symbols, std::string_view parameter, bool y,
              const AddedSigns& added)
        : symbols_(symbols), parameter_(parameter), y_(y), added_(&added) {}

    // All of the symbols. `after_result` says that the line goes on from the result above it.
    TypedRow read(bool after_result) {
        Row line{.row = {.after_result = after_result}, .operand = after_result, .top = true};
        read_items(line, symbols_.size() - 1, TokenKind::End);
        line.row.to = symbols_.back().token.to;
        return std::move(line.row);
    }

  private:
    // A row, while it is read.
    struct Row {
        TypedRow row{};
        std::size_t term = 0;   // the item that a / takes as the start of its numerator
        std::size_t value = 0;  // the item that an nCr takes as the start of its 10
        bool operand = false;   // the last item is a number, a name, a ) ...: a − is between two
        bool call = false;      // the last item is the name of a function, so a ( belongs to it
        bool top = false;       // the whole line
        bool chance = false;    // in P(85 < X < 115)
        // The second = of P(X < a = 0.95 ends that P( ), because there is no ).
        std::size_t signs = 0;
        bool closed = true;
    };
    // A denominator, an exponent, or what is under a root.
    struct Part {
        TypedRow row{};
        bool closed = false;  // it was in parentheses
    };

    TokenKind kind() const { return symbols_[next_].token.kind; }
    // Where the last symbol ends.
    std::size_t end() const { return next_ == 0 ? 0 : symbols_[next_ - 1].token.to; }

    TypedItem item_for(TypedKind kind, const Token& token, std::string_view text,
                       std::string_view typed) const {
        return {.kind = kind,
                .text = std::string(text),
                .typed = std::string(typed),
                .space = is_after_space(token),
                .whole = std::ranges::contains(added_->wholes, token.from),
                .from = token.from,
                .to = token.to};
    }
    bool is_after_space(const Token& token) const {
        return token.space && !std::ranges::contains(added_->spaces, token.from - 1);
    }
    // Whether nobody has typed these parentheses, which only say how far something goes.
    bool is_added(const TypedItem& group) const {
        return std::ranges::contains(added_->around, group.from);
    }
    // Whether nobody has left the denominator, the exponent or the root before this token.
    bool is_right_behind(const Token& token) const {
        return !token.space || std::ranges::contains(added_->spaces_right_behind, token.from - 1);
    }

    // Reads up to the symbol `limit`, or to one that ends what the row is in: `closing` is Close in
    // parentheses, CloseBracket in [ ], Bar in |x|, and else End.
    void read_items(Row& r, std::size_t limit, TokenKind closing) {
        while (next_ < limit) {
            const Token& token = symbols_[next_].token;
            const bool call = std::exchange(r.call, false);
            const std::size_t first = r.row.items.size();
            const bool right_behind =
                first > 0 && is_open_part(r.row.items.back()) && is_right_behind(token);
            if (starts_value(symbols_[next_]) || (token.kind == TokenKind::Open && !call) ||
                (token.kind == TokenKind::OpenBracket && !can_be_index(symbols_, next_))) {
                r.value = first;
            }
            switch (token.kind) {
                case TokenKind::Number: {
                    // 2 1/2, where nothing is between the numbers: only the 1 is above the 2.
                    const bool multiplies =
                        next_ > 0 && ends_before_number(symbols_[next_ - 1].token.kind);
                    if (r.operand && !multiplies) r.term = r.row.items.size();
                    add_letters(r, token, 0, token.text.size(), TypedKind::Digit);
                    r.operand = true;
                    ++next_;
                    break;
                }
                case TokenKind::Word:
                    read_word(r, limit);
                    break;
                case TokenKind::Plus:
                case TokenKind::Minus: {
                    const bool plus = token.kind == TokenKind::Plus;
                    // The − of −1/2 stays in front of the fraction, but not that of sin −x/2.
                    const bool starts = r.operand || !ends_with_function(r.row.items);
                    r.row.items.push_back(
                        item_for(r.operand ? TypedKind::Operator : TypedKind::Sign, token,
                                 plus ? "+" : "−", plus ? "+" : "-"));
                    if (starts) r.term = r.row.items.size();
                    r.value = r.row.items.size();
                    r.operand = false;
                    ++next_;
                    break;
                }
                case TokenKind::Times: {
                    TypedItem dot = item_for(TypedKind::Operator, token, "·", "*");
                    dot.added = std::ranges::contains(added_->dots, token.from);
                    r.row.items.push_back(std::move(dot));
                    r.value = r.row.items.size();
                    r.operand = false;
                    ++next_;
                    break;
                }
                case TokenKind::Divide:
                    read_fraction(r, limit);
                    break;
                case TokenKind::Caret: {
                    TypedItem power = item_for(TypedKind::Power, token, "", "^");
                    const std::size_t part_end = end_of_part(limit);
                    ++next_;
                    Part exponent = read_part(part_end);
                    power.open = !exponent.closed;
                    power.to = end();
                    power.rows.push_back(std::move(exponent.row));
                    add(r, std::move(power));
                    r.call = call;  // sin^2(x), and sin^2 -x, where the - is not between two things
                    if (ends_with_function(r.row.items)) r.operand = false;
                    break;
                }
                case TokenKind::Root:
                    read_root(r, limit);
                    break;
                case TokenKind::Integral:
                    read_integral(r, limit);
                    break;
                case TokenKind::Open:
                case TokenKind::OpenBracket:
                    if (depth_ == 2 * expr::kMaxNestingDepth) {
                        const std::string_view sign = token.kind == TokenKind::Open ? "(" : "[";
                        r.row.items.push_back(item_for(TypedKind::Wrong, token, sign, sign));
                        ++next_;
                        break;
                    }
                    add_group(r, read_group(limit), call, limit);
                    break;
                case TokenKind::Bar: {
                    if (closing == TokenKind::Bar && r.operand) return;
                    if (depth_ == 2 * expr::kMaxNestingDepth) {
                        r.row.items.push_back(item_for(TypedKind::Wrong, token, "|", "|"));
                        ++next_;
                        break;
                    }
                    TypedItem bars = item_for(TypedKind::Bars, token, "", "|");
                    ++next_;
                    ++depth_;
                    Row inside = nested();
                    read_items(inside, limit, TokenKind::Bar);
                    --depth_;
                    bars.open = next_ == limit || kind() != TokenKind::Bar;
                    if (!bars.open) ++next_;
                    bars.to = end();
                    bars.rows.push_back(std::move(inside.row));
                    add(r, std::move(bars));
                    break;
                }
                case TokenKind::Close:
                case TokenKind::CloseBracket:
                    if (closing != TokenKind::End) return;  // in |x) it is of a ( before the |
                    add_wrong(r, token);
                    break;
                case TokenKind::Comma:
                    if (closes(closing)) return;
                    r.row.items.push_back(
                        item_for(r.top ? TypedKind::Comma : TypedKind::Wrong, token, ",", ","));
                    start_term(r);
                    break;
                case TokenKind::Semicolon:
                    if (closing == TokenKind::CloseBracket) return;
                    r.row.items.push_back(item_for(TypedKind::Wrong, token, ";", ";"));
                    start_term(r);
                    break;
                case TokenKind::Dots:
                    r.row.items.push_back(item_for(
                        closing == TokenKind::CloseBracket ? TypedKind::Dots : TypedKind::Wrong,
                        token, "…", "..."));
                    start_term(r);
                    break;
                case TokenKind::Prime:
                case TokenKind::Degree:
                case TokenKind::Factorial: {
                    const auto [text, typed] = mark(token.kind);
                    r.row.items.push_back(item_for(TypedKind::Mark, token, text, typed));
                    r.call = call;  // f'(x)
                    ++next_;
                    break;
                }
                case TokenKind::Equals:
                case TokenKind::Tilde:
                case TokenKind::Less:
                case TokenKind::LessEqual:
                case TokenKind::Greater:
                case TokenKind::GreaterEqual: {
                    if (token.kind == TokenKind::Equals && r.signs > 0 && !r.closed) return;
                    const auto [text, typed] = relation(token.kind);
                    const bool good = r.top || (r.chance && token.kind != TokenKind::Tilde);
                    r.row.items.push_back(item_for(good ? TypedKind::Relation : TypedKind::Wrong,
                                                   token, text, typed));
                    ++r.signs;
                    start_term(r);
                    break;
                }
                case TokenKind::Unknown:
                    add_wrong(r, token);
                    break;
                case TokenKind::End:  // not reached
                    return;
            }
            if (right_behind && first < r.row.items.size() && is_operand(r.row.items[first]) &&
                !is_digit(r.row.items[first])) {
                r.row.items[first].right_behind = true;
            }
        }
    }

    // Whether an nCr behind it takes it, and not what is before it: the 10 of 2·10 nCr 3.
    static bool starts_value(const Symbol& symbol) {
        switch (symbol.token.kind) {
            case TokenKind::Number:
            case TokenKind::Root:
            case TokenKind::Integral:
            case TokenKind::Bar:
                return true;
            case TokenKind::Word:
                return symbol.meaning != Meaning::Choice;
            default:
                return false;
        }
    }

    // Whether the items end with a function that takes what comes next: sin, sin^2 or sin −.
    static bool ends_with_function(std::span<const TypedItem> items) {
        while (!items.empty() && items.back().kind == TypedKind::Sign) {
            items = items.first(items.size() - 1);
        }
        return ends_with_builtin(items);
    }

    // What is seen and what is typed.
    static std::pair<std::string_view, std::string_view> mark(TokenKind kind) {
        if (kind == TokenKind::Factorial) return {"!", "!"};
        return kind == TokenKind::Prime ? std::pair("′", "'") : std::pair("°", "°");
    }
    static std::pair<std::string_view, std::string_view> relation(TokenKind kind) {
        switch (kind) {
            case TokenKind::Tilde:
                return {"∼", "~"};
            case TokenKind::Less:
                return {"<", "<"};
            case TokenKind::LessEqual:
                return {"≤", "<="};
            case TokenKind::Greater:
                return {">", ">"};
            case TokenKind::GreaterEqual:
                return {"≥", ">="};
            default:
                return {"=", "="};
        }
    }

    // After an =, a comma or a ) without a (: what comes now is a new expression.
    void start_term(Row& r) {
        r.term = r.value = r.row.items.size();
        r.operand = false;
        ++next_;
    }

    static void add(Row& r, TypedItem item) {
        r.row.items.push_back(std::move(item));
        r.operand = true;
    }

    void add_wrong(Row& r, const Token& token) {
        const std::string text = token.kind == TokenKind::Close          ? ")"
                                 : token.kind == TokenKind::CloseBracket ? "]"
                                                                         : token.text;
        r.row.items.push_back(item_for(TypedKind::Wrong, token, text, text));
        if (closes(token.kind)) return start_term(r);  // it ends what is before it
        ++next_;
    }

    // One item for each letter or digit of a token from its byte `begin` up to `last`.
    void add_letters(Row& r, const Token& token, std::size_t begin, std::size_t last,
                     TypedKind kind) const {
        const bool plain = token.to - token.from == token.text.size();
        const bool goes_on = begin > 0;
        for (std::size_t i = begin; i < last;) {
            const std::size_t length = expr::decode_utf8(token.text, i).length;
            const std::string_view letter = std::string_view(token.text).substr(i, length);
            TypedItem item = item_for(kind, token, letter == "-" ? "−" : letter, letter);
            item.joined = goes_on || i > begin;
            item.space = item.space && !item.joined;
            item.whole = item.whole && !item.joined;
            if (plain) {
                item.from = token.from + i;
                item.to = item.from + length;
            }
            add(r, std::move(item));
            i += length;
        }
    }

    // A variable, or a function of the sheet.
    void add_name(Row& r, const Token& token) const {
        const std::string_view name = token.text;
        const NameParts parts = parts_of_name(name);
        if (!parts.greek.empty()) {
            TypedItem letter = item_for(TypedKind::Letter, token, parts.greek, parts.main);
            if (token.to - token.from == name.size()) letter.to = token.from + parts.main.size();
            add(r, std::move(letter));
        } else {
            const bool one = expr::decode_utf8(name, 0).length == parts.main.size();
            add_letters(r, token, 0, parts.main.size(), one ? TypedKind::Letter : TypedKind::Word);
        }
        if (!parts.lowered.empty()) {
            add_letters(r, token, name.size() - parts.lowered.size(), name.size(),
                        TypedKind::Lowered);
        } else if (name.size() > parts.main.size()) {  // v_, and more to come
            add_letters(r, token, parts.main.size(), name.size(), TypedKind::Lowered);
        }
    }

    void read_word(Row& r, std::size_t limit) {
        const Symbol& word = symbols_[next_];
        const Token& token = word.token;
        const bool before_open =
            next_ + 1 < limit && symbols_[next_ + 1].token.kind == TokenKind::Open;
        switch (word.meaning) {
            case Meaning::Integral:
                return read_integral(r, limit);
            case Meaning::Differential:
                if (token.text == "d" && symbols_[next_ + 1].is_differential()) {
                    r.row.items.push_back(item_for(TypedKind::Differential, token, "d", "d"));
                } else {
                    add_name(r, token);
                }
                break;
            case Meaning::Ans:
                add_letters(r, token, 0, token.text.size(), TypedKind::Upright);
                break;
            case Meaning::Constant:
                if (word.builtin->id == Builtin::Pi) {
                    add(r, item_for(TypedKind::Letter, token, "π", token.text));
                } else {
                    add_name(r, token);
                }
                break;
            case Meaning::Builtin: {
                const Builtin id = word.builtin->id;
                const bool raised =
                    next_ + 1 < limit && symbols_[next_ + 1].token.kind == TokenKind::Caret;
                if ((id == Builtin::Sqrt || id == Builtin::Cbrt) && !raised) {
                    return read_root(r, limit);
                }
                if ((id == Builtin::Abs || id == Builtin::Root) && before_open &&
                    read_abs_or_root(r, limit, id == Builtin::Abs)) {
                    return;
                }
                add_letters(r, token, 0, token.text.size(), TypedKind::Upright);
                r.operand = false;  // sin −x
                r.call = true;
                break;
            }
            case Meaning::Function:
                add_name(r, token);
                r.call = true;
                break;
            case Meaning::Choice:
                return read_choice(r, limit);
            case Meaning::Special:
                if (is_choice(*word.special) && before_open && read_choice_of_two(r, limit)) return;
                add_letters(r, token, 0, token.text.size(), kind_of_function(token.text));
                r.operand = false;
                r.call = true;
                break;
            case Meaning::Probability:
                add_letters(r, token, 0, token.text.size(), kind_of_function(token.text));
                r.call = chance_ = true;
                break;
            case Meaning::Distribution:
                if (token.text == "chi2") {
                    add(r, item_for(TypedKind::Letter, token, "χ²", token.text));
                } else {
                    add_letters(r, token, 0, token.text.size(), kind_of_function(token.text));
                }
                r.call = true;
                break;
            case Meaning::Unknown:
                add_name(r, token);
                r.call = before_open || symbols_[next_ + 1].token.kind == TokenKind::Prime;
                break;
            default:
                add_name(r, token);
                break;
        }
        ++next_;
    }

    // P and E are letters as in a textbook, but stdev and Geo are upright as sin is.
    static TypedKind kind_of_function(std::string_view name) {
        return name.size() == 1 ? TypedKind::Letter : TypedKind::Upright;
    }

    static bool is_choice(const SpecialFunction& function) {
        return function.id == SpecialId::Combinations || function.id == SpecialId::Permutations;
    }

    // The symbol after the last one that belongs to the / or ^ or root or nCr that is next.
    std::size_t end_of_part(std::size_t limit) const {
        return std::clamp(symbols_[next_].end, next_ + 1, limit);
    }

    Row nested() const { return {.row = {.from = end(), .to = end()}}; }

    // A denominator, an exponent, or what is under a root without parentheses.
    Part read_part(std::size_t limit) {
        Row inside = nested();
        if (next_ < limit && kind() == TokenKind::Open && depth_ < 2 * expr::kMaxNestingDepth) {
            TypedItem group = read_group(limit);
            if (next_ == limit && only_say_where(group)) {
                const bool typed = !is_added(group);
                return {std::move(group.rows[0]), typed};
            }
            add_group(inside, std::move(group), false, limit);
        }
        read_items(inside, limit, TokenKind::End);
        inside.row.to = end();
        return {std::move(inside.row)};
    }

    void read_fraction(Row& r, std::size_t limit) {
        add_with_two_rows(r, item_for(TypedKind::Fraction, symbols_[next_].token, "", "/"), r.term,
                          limit);
    }

    // 10 nCr 3, once the 10 is read, or n nCr as long as nothing is behind it.
    void read_choice(Row& r, std::size_t limit) {
        add_with_two_rows(r, choice(symbols_[next_]), r.value, limit);
    }

    static TypedItem choice(const Symbol& word) {
        return {.kind = TypedKind::Choice,
                .text = word.special->id == SpecialId::Combinations ? "C" : "P",
                .typed = std::string(word.special->name),
                .space = false,
                .from = word.token.from,
                .to = word.token.to};
    }

    // Adds a fraction or 10 nCr 3, whose upper row are the items from `first` on, and whose lower
    // one comes after the / or nCr that is next.
    void add_with_two_rows(Row& r, TypedItem item, std::size_t first, std::size_t limit) {
        first = std::min(first, r.row.items.size());
        TypedRow above{.from = item.from, .to = item.from};
        const auto begin = r.row.items.begin() + static_cast<std::ptrdiff_t>(first);
        above.items.assign(std::make_move_iterator(begin),
                           std::make_move_iterator(r.row.items.end()));
        r.row.items.erase(begin, r.row.items.end());
        if (!above.items.empty()) {
            above.from = above.items.front().from;
            item.space = std::exchange(above.items.front().space, false);
        }
        item.from = above.from;
        if (first == 0 && item.kind == TypedKind::Fraction) {
            above.after_result = std::exchange(r.row.after_result, false);
        }
        if (above.items.size() == 1 && only_say_where(above.items[0]) && !above.after_result) {
            TypedRow inside = std::move(above.items[0].rows[0]);
            above = std::move(inside);
        }
        const std::size_t part_end = end_of_part(limit);
        ++next_;
        Part below = read_part(part_end);
        item.open = !below.closed;
        item.to = end();
        item.rows.push_back(std::move(above));
        item.rows.push_back(std::move(below.row));
        add(r, std::move(item));
        // What comes next can take this item, but no part of it.
        r.value = first;
        r.term = std::min(r.term, first);
    }

    // nCr(10, 3) looks as 10 nCr 3 does. Returns false if it has too many values for that; then
    // nothing is read.
    bool read_choice_of_two(Row& r, std::size_t limit) {
        const std::size_t start = next_++;
        TypedItem group = read_group(limit);
        if (group.rows.size() > 2) {
            next_ = start;
            return false;
        }
        TypedItem item = choice(symbols_[start]);
        item.space = is_after_space(symbols_[start].token);
        if (group.open) item.typed += "(";
        item.open = group.open || is_added(group);
        item.to = end();
        item.rows = std::move(group.rows);
        if (item.rows.size() == 1) {
            const std::size_t at = item.rows[0].to;
            item.rows.push_back({.from = at, .to = at});
        }
        add(r, std::move(item));
        return true;
    }

    // √2x, √(x+1), sqrt(x+1).
    void read_root(Row& r, std::size_t limit) {
        const Symbol& sign = symbols_[next_];
        const bool cube = sign.token.kind == TokenKind::Root ? sign.token.text == "cbrt"
                                                             : sign.builtin->id == Builtin::Cbrt;
        const bool word = sign.token.kind == TokenKind::Word;
        TypedItem root = item_for(TypedKind::Root, sign.token, cube ? "3" : "",
                                  word   ? sign.token.text
                                  : cube ? "∛"
                                         : "√");
        std::size_t part_end = end_of_part(limit);
        ++next_;
        Part inside{.row = nested().row};
        if (next_ < limit && kind() == TokenKind::Open) {
            TypedItem group = read_group(limit);
            if (only_say_where(group)) {
                const bool typed = !is_added(group);
                inside = {std::move(group.rows[0]), typed};
            } else {
                inside.row.items.push_back(std::move(group));
                inside.row.to = end();
            }
        } else {
            inside = read_part(part_end);
        }
        root.open = !inside.closed;
        root.to = end();
        root.rows.push_back(std::move(inside.row));
        add(r, std::move(root));
    }

    // abs(x) as |x|, and root(8, 3) as a root. Returns false if it has too many values for that;
    // then nothing is read.
    bool read_abs_or_root(Row& r, std::size_t limit, bool abs) {
        const std::size_t start = next_++;
        TypedItem group = read_group(limit);
        if (group.rows.size() > (abs ? 1 : 2)) {
            next_ = start;
            return false;
        }
        const Token& word = symbols_[start].token;
        TypedItem item = item_for(abs ? TypedKind::Bars : TypedKind::Root, word, "", word.text);
        item.open = group.open;
        item.to = end();
        item.rows = std::move(group.rows);
        if (!abs && item.rows.size() == 1) {
            const std::size_t at = item.rows[0].to;
            item.rows.push_back({.from = at, .to = at});
        }
        add(r, std::move(item));
        return true;
    }

    // From ( to ), or from [ to ], with a row for each part between commas. The end of the row
    // closes it. With a ; between [ and ], it is a matrix.
    TypedItem read_group(std::size_t limit) {
        const bool brackets = kind() == TokenKind::OpenBracket;
        const bool index = can_be_index(symbols_, next_);
        const TokenKind closing = brackets ? TokenKind::CloseBracket : TokenKind::Close;
        TypedItem group = item_for(brackets ? TypedKind::Brackets : TypedKind::Parentheses,
                                   symbols_[next_].token, "", brackets ? "[" : "(");
        const bool chance = std::exchange(chance_, false) && !brackets;
        const bool closed = !chance || is_closed(next_, limit);
        std::vector<std::size_t> ends;  // how many parts are before each ;
        ++depth_;
        do {
            if (kind() == TokenKind::Semicolon) ends.push_back(group.rows.size());
            ++next_;  // the (, the comma or the ;
            Row part = nested();
            part.chance = chance;
            part.closed = closed;
            read_items(part, limit, closing);
            part.row.to = end();
            group.rows.push_back(std::move(part.row));
        } while (next_ < limit &&
                 (kind() == TokenKind::Comma || (brackets && kind() == TokenKind::Semicolon)));
        --depth_;
        group.open = next_ == limit || kind() != closing;
        if (!group.open) {
            group.open = std::ranges::contains(added_->closing, symbols_[next_].token.from);
            ++next_;
        }
        group.to = end();
        if (!ends.empty()) {
            make_lines(group, std::move(ends));
        } else if (brackets && !index && !group.open) {
            make_lines_of_lists(group);
        }
        return group;
    }

    // [3, 5], and not a [3, 5 that nobody has closed.
    static bool is_list(const TypedItem& item) {
        return item.kind == TypedKind::Brackets && !item.open;
    }

    // Makes a matrix of [2, 1; 1, -1]. A line can be a list, as in [[2, 1]; [1, -1]].
    static void make_lines(TypedItem& group, std::vector<std::size_t> ends) {
        std::vector<std::vector<TypedRow>> lines;
        ends.push_back(group.rows.size());
        std::size_t columns = 0;
        for (std::size_t first = 0; const std::size_t end : ends) {
            const auto begin = group.rows.begin();
            std::vector<TypedRow> line(
                std::make_move_iterator(begin + static_cast<std::ptrdiff_t>(first)),
                std::make_move_iterator(begin + static_cast<std::ptrdiff_t>(end)));
            first = end;
            const bool alone = std::ranges::all_of(
                line | std::views::drop(1), [](const auto& box) { return box.items.empty(); });
            if (alone && line[0].items.size() == 1 && is_list(line[0].items[0])) {
                std::vector<TypedRow> inside = std::move(line[0].items[0].rows);
                line = std::move(inside);
            }
            columns = std::max(columns, line.size());
            lines.push_back(std::move(line));
        }
        // With so many empty boxes its text would be too long for a line.
        if (lines.size() * columns > expr::kMaxInputLength) return join_lines(group, lines);
        make_matrix(group, std::move(lines));
    }

    // Each ; is only a sign between two numbers then.
    static void join_lines(TypedItem& group, std::vector<std::vector<TypedRow>>& lines) {
        group.rows.clear();
        for (std::vector<TypedRow>& line : lines) {
            auto next = line.begin();
            if (!group.rows.empty()) {
                TypedRow& last = group.rows.back();
                last.items.push_back({.kind = TypedKind::Wrong,
                                      .text = ";",
                                      .typed = ";",
                                      .from = last.to,
                                      .to = next->from});
                std::ranges::move(next->items, std::back_inserter(last.items));
                last.to = next->to;
                ++next;
            }
            group.rows.insert(group.rows.end(), std::make_move_iterator(next),
                              std::make_move_iterator(line.end()));
        }
    }

    // Makes a matrix of [[2, 1], [1, -1]], and of [[2, 1][1, -1]] as a TI-84 has it. As long as the
    // last ] is missing, they stay as they are typed.
    static void make_lines_of_lists(TypedItem& group) {
        const bool lists = std::ranges::all_of(group.rows, [](const TypedRow& part) {
            return !part.items.empty() && std::ranges::all_of(part.items, is_list);
        });
        if (!lists) return;
        std::vector<std::vector<TypedRow>> lines;
        for (TypedRow& part : group.rows) {
            for (TypedItem& list : part.items) lines.push_back(std::move(list.rows));
        }
        make_matrix(group, std::move(lines));
    }

    // Whether there is a ) for the symbol `open` before the symbol `limit`.
    bool is_closed(std::size_t open, std::size_t limit) const {
        int depth = 0;
        for (std::size_t k = open; k < limit; ++k) {
            if (symbols_[k].token.kind == TokenKind::Open) ++depth;
            if (symbols_[k].token.kind == TokenKind::Close && --depth == 0) return true;
        }
        return false;
    }

    // Parentheses around only a fraction are not shown either: x(1/2) is x½. But 2(1/2) keeps them,
    // because 2½ looks like 5/2, and so do (1/2)^2 and sin(x/2).
    void add_group(Row& r, TypedItem group, bool call, std::size_t limit) {
        const bool after_digit =
            !r.row.items.empty() && r.row.items.back().kind == TypedKind::Digit;
        const bool raised =
            next_ < limit && (kind() == TokenKind::Caret || kind() == TokenKind::Degree ||
                              kind() == TokenKind::Prime || kind() == TokenKind::Factorial);
        if (!call && !after_digit && !raised && only_say_where(group) &&
            is_lone(group.rows[0], TypedKind::Fraction)) {
            TypedItem fraction = std::move(group.rows[0].items[0]);
            fraction.space = group.space;
            fraction.open = fraction.open && is_added(group);
            fraction.from = group.from;
            fraction.to = group.to;
            return add(r, std::move(fraction));
        }
        add(r, std::move(group));
    }

    // ∫(x^2, 0, 1), and ∫(x^2, x, 0, 1) as ∫(x^2 dx, 0, 1).
    void read_integral(Row& r, std::size_t limit) {
        const Symbol& sign = symbols_[next_];
        TypedItem integral =
            item_for(TypedKind::Integral, sign.token, "x",
                     sign.token.kind == TokenKind::Integral ? "∫" : sign.token.text);
        ++next_;
        TypedRow empty{.from = end(), .to = end()};
        std::vector<TypedRow> parts;
        if (next_ < limit && kind() == TokenKind::Open) {
            const std::size_t first = next_ + 1;
            TypedItem group = read_group(limit);
            integral.open = group.open;
            integral.to = end();
            parts = std::move(group.rows);
            empty.from = empty.to = parts.back().to;
            integral.text = is_over(first, next_);
        }
        if (parts.size() == 4 && is_name(parts[1])) {
            TypedItem d{.kind = TypedKind::Differential,
                        .text = "d",
                        .typed = "d",
                        .space = true,
                        .from = parts[1].from,
                        .to = parts[1].from};
            parts[0].items.push_back(std::move(d));
            std::ranges::move(parts[1].items, std::back_inserter(parts[0].items));
            parts.erase(parts.begin() + 1);
            integral.text.clear();
        }
        while (parts.size() < 3) parts.push_back(empty);
        for (; parts.size() > 3; parts.erase(parts.begin() + 3)) {  // too many: nothing is lost
            TypedItem comma{.kind = TypedKind::Wrong, .text = ",", .typed = ","};
            comma.from = comma.to = parts[2].to;
            parts[2].items.push_back(std::move(comma));
            std::ranges::move(parts[3].items, std::back_inserter(parts[2].items));
            parts[2].to = parts[3].to;
        }
        integral.rows.push_back(std::move(parts[1]));
        integral.rows.push_back(std::move(parts[2]));
        integral.rows.push_back(std::move(parts[0]));
        add(r, std::move(integral));
    }

    static bool is_name(const TypedRow& row) {
        return !row.items.empty() &&
               (row.items[0].kind == TypedKind::Letter || row.items[0].kind == TypedKind::Word) &&
               std::ranges::all_of(row.items | std::views::drop(1), &TypedItem::joined);
    }

    // What an integral with the symbols from `first` up to `last` in its parentheses is over, as in
    // the parser: x, or if there is no x, the one name that nothing defines. "" if the dx is typed.
    std::string is_over(std::size_t first, std::size_t last) const {
        const std::span<const Symbol> body = first_value(first, last);
        if (symbols_[last].is_differential() ||
            std::ranges::any_of(body, &Symbol::is_differential)) {
            return "";
        }
        std::vector<std::string_view> undefined;
        bool parameter = false;
        for (std::size_t i = 0; i < body.size(); ++i) {
            const std::string_view name = body[i].token.text;
            if (body[i].token.kind != TokenKind::Word) continue;
            if (name == "x" || (name == "y" && y_)) return "x";
            parameter = parameter || body[i].meaning == Meaning::Parameter;
            const TokenKind after = symbols_[first + i + 1].token.kind;
            if (body[i].meaning == Meaning::Unknown && after != TokenKind::Open &&
                after != TokenKind::Prime && !std::ranges::contains(undefined, name)) {
                undefined.push_back(name);
            }
        }
        if (undefined.size() == 1) return std::string(undefined[0]);
        return undefined.empty() && parameter ? std::string(parameter_) : "x";
    }

    // The symbols from `first` up to the first comma that is not in parentheses, or up to `last`.
    std::span<const Symbol> first_value(std::size_t first, std::size_t last) const {
        int depth = 0;
        std::size_t end = first;
        for (; end < last; ++end) {
            const TokenKind kind = symbols_[end].token.kind;
            if (opens(kind)) ++depth;
            if (closes(kind)) --depth;
            if (kind == TokenKind::Comma && depth == 0) break;
        }
        return symbols_.subspan(first, end - first);
    }

    std::span<const Symbol> symbols_;
    std::string_view parameter_;
    bool y_;
    const AddedSigns* added_;
    std::size_t next_ = 0;   // index of the next symbol to read
    std::size_t depth_ = 0;  // parentheses, brackets and bars that are inside each other
    bool chance_ = false;    // the P of P(X < 3) was just read, so the next ( is its
};

// A text that is much too long for a line, sign by sign: it can still be seen and deleted.
constexpr std::size_t kLongestRead = 2 * expr::kMaxInputLength;  // in bytes

TypedRow sign_by_sign(std::string_view text) {
    TypedRow row{.to = text.size()};
    for (std::size_t i = 0; i < text.size();) {
        const std::size_t length = expr::decode_utf8(text, i).length;
        const std::string sign(text.substr(i, length));
        row.items.push_back(
            {.kind = TypedKind::Wrong, .text = sign, .typed = sign, .from = i, .to = i + length});
        i += length;
    }
    return row;
}

}  // namespace

TypedRow read_typed(std::string_view text, const Names& names, std::string_view parameter,
                    bool line, const AddedSigns& added) try {
    if (text.size() > kLongestRead) return sign_by_sign(text);
    const std::vector<Token> tokens = all_tokens(text, added.wholes);
    const std::vector<Symbol> symbols = symbols_of(tokens, names, parameter);
    const TokenKind first = tokens.front().kind;
    const bool after_result =
        line &&
        (first == TokenKind::Plus || first == TokenKind::Times || first == TokenKind::Divide ||
         first == TokenKind::Caret) &&
        tokens[first_sign(tokens, TokenKind::Equals)].kind == TokenKind::End &&
        tokens[first_sign(tokens, TokenKind::Tilde)].kind == TokenKind::End;
    TypedRow row = RowReader(symbols, parameter, names.y, added).read(after_result);
    if (line && is_in_rows(tokens, symbols)) {
        for (TypedItem& item : row.items) {
            if (item.kind == TypedKind::Comma) item.kind = TypedKind::NextRow;
        }
    }
    return row;
} catch (const std::exception&) {  // a mistake in Calc: the line can still be seen and deleted
    return sign_by_sign(text);
}

bool look_same(const TypedRow& one, const TypedRow& other) {
    return std::ranges::equal(one.items, other.items, [](const TypedItem& a, const TypedItem& b) {
        if (a.rows.empty() != b.rows.empty()) return false;
        if (a.rows.empty()) return a.text == b.text;
        const bool sign =
            a.kind == TypedKind::Root || a.kind == TypedKind::Choice || a.kind == TypedKind::Matrix;
        return a.kind == b.kind && (!sign || a.text == b.text) &&
               std::ranges::equal(a.rows, b.rows, look_same);
    });
}

}  // namespace calc::sheet
