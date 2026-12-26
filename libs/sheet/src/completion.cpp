#include "calc/sheet/completion.hpp"

#include <algorithm>
#include <span>
#include <string_view>
#include <utility>

#include "calc/expr/builtins.hpp"
#include "calc/expr/utf8.hpp"
#include "names.hpp"
#include "symbols.hpp"

namespace calc::sheet {
namespace {

constexpr std::size_t kMost = 5;

// The names that every sheet knows. Those of two letters, such as ln, are typed already when they
// could be in the list.
struct KnownName {
    std::string_view typed;
    std::string_view shown;
    std::string_view detail;
    bool takes_parentheses;  // √, root and ∫ have boxes instead
};
constexpr KnownName kKnownNames[] = {
    {"sqrt", "√", "Square root", false},
    {"cbrt", "∛", "Cube root", false},
    {"root(", "root", "Any root, as in root(8, 3)", false},
    {"abs", "|x|", "Absolute value", true},
    {"sin", "sin", "Sine", true},
    {"cos", "cos", "Cosine", true},
    {"tan", "tan", "Tangent", true},
    {"asin", "asin", "Inverse sine", true},
    {"acos", "acos", "Inverse cosine", true},
    {"atan", "atan", "Inverse tangent", true},
    {"arcsin", "arcsin", "Inverse sine", true},
    {"arccos", "arccos", "Inverse cosine", true},
    {"arctan", "arctan", "Inverse tangent", true},
    {"log", "log", "Logarithm with base 10", true},
    {"exp", "exp", "Power of e", true},
    {"int", "∫", "Integral", false},
    {"Ans", "Ans", "The result above", false},
};
constexpr std::string_view kDegrees = "degrees";

char lower(char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; }

bool starts_with_any_case(std::string_view name, std::string_view letters) {
    return name.size() >= letters.size() &&
           std::ranges::equal(name.substr(0, letters.size()), letters, {}, lower, lower);
}

// The characters of a text, one by one.
std::vector<std::string> keys_of(std::string_view text) {
    std::vector<std::string> keys;
    for (std::size_t i = 0; i < text.size(); i += keys.back().size()) {
        keys.emplace_back(text.substr(i, expr::decode_utf8(text, i).length));
    }
    return keys;
}

const TypedRow& row_of(const Editor& editor, const Place& place) {
    const TypedRow* row = &editor.row();
    for (std::size_t i = 0; i < place.way.size(); i += 2) {
        row = &row->items[place.way[i]].rows[place.way[i + 1]];
    }
    return *row;
}

// Where the letters begin that end at the cursor. The r of x^ra is in the exponent.
Place start_of(std::string_view letters, const Editor& editor) {
    // The _ of v_max is not seen.
    const auto count = [](std::string_view typed) {
        return typed.size() - static_cast<std::size_t>(std::ranges::count(typed, '_'));
    };
    Place place = editor.caret();
    for (std::size_t left = count(letters); left > 0 && place.at > 0;) {
        --place.at;
        const TypedItem& item = row_of(editor, place).items[place.at];
        if (item.rows.empty()) {
            left -= std::min(left, count(item.typed));
        } else {
            const std::size_t last = item.kind == TypedKind::Fraction ? 1 : 0;
            place.way.insert(place.way.end(), {place.at, last});
            place.at = item.rows[last].items.size();
        }
    }
    return place;
}

bool has_two_letters(std::string_view word) {
    return std::ranges::count_if(word, [](char byte) {
               return !expr::is_continuation_byte(byte) && byte != '_' &&
                      !(byte >= '0' && byte <= '9');
           }) >= 2;
}

// What the letters in a word mean.
std::vector<Symbol> meanings(std::string_view word, const Names& names,
                             std::string_view parameter) {
    std::vector<Token> tokens(2);
    tokens[0] = {.kind = TokenKind::Word, .text = std::string(word), .to = word.size()};
    std::vector<Symbol> symbols = symbols_of(tokens, names, parameter);
    symbols.pop_back();  // End
    return symbols;
}

bool is_part_of_name(const TypedItem& item) {
    return item.kind == TypedKind::Letter || item.kind == TypedKind::Word ||
           item.kind == TypedKind::Upright || item.kind == TypedKind::Lowered ||
           item.kind == TypedKind::Digit;
}

// Whether a 30 could be before the word, so that the word can be the ° of 30°.
bool can_have_degrees(TokenKind before) {
    return before == TokenKind::Number || before == TokenKind::Word || before == TokenKind::Close;
}

class Finder {
  public:
    Finder(const Sheet& sheet, std::size_t line)
        : sheet_(&sheet), line_(line), names_(sheet.names(line)) {
        // While a name is typed into v = m ti, the ti is a letter to look for.
        for (const std::string& letter : sheet.lines()[line].letters) {
            names_.variables.erase(letter);
        }
        for (const std::string& name : names_.variables) {
            if (!sheet.names().variables.contains(name)) columns_.push_back(name);
        }
    }

    Completions find(const Editor& editor) {
        if (editor.after_space() || editor.selection()) return {};
        const Place& caret = editor.caret();
        const std::vector<TypedItem>& items = row_of(editor, caret).items;
        if (caret.at < items.size()) {
            const TypedItem& next = items[caret.at];
            if (is_part_of_name(next) && !next.space) return {};  // in the middle of a word
            called_ = next.kind == TypedKind::Parentheses && !next.space;
            at_end_ = false;
        }
        const bool defines =
            caret.way.empty() && std::any_of(items.begin() + static_cast<std::ptrdiff_t>(caret.at),
                                             items.end(), [](const TypedItem& item) {
                                                 return item.kind == TypedKind::Relation &&
                                                        item.typed == "=";
                                             });

        const std::string text = editor.text_before_caret();
        const std::vector<Token> tokens = all_tokens(text);
        if (tokens.size() < 2) return {};
        const Token& word = tokens[tokens.size() - 2];
        if (word.kind != TokenKind::Word || word.to != text.size()) return {};
        // The name that the line itself defines is a new one.
        if (defines && tokens.size() == 2) return {};
        after_operand_ = tokens.size() > 2 && can_have_degrees(tokens[tokens.size() - 3].kind);
        after_space_ = word.space;
        // 1/v can become 1/v = 1/f - 1/u, which looks for the f.
        const bool is_left = std::ranges::none_of(tokens, [](const Token& token) {
            return token.kind == TokenKind::Equals || token.kind == TokenKind::Tilde;
        });
        if (is_left) {
            for (const Table& table : sheet_->tables()) {
                for (const Column& column : table.columns()) columns_.push_back(column.name);
            }
        }

        const std::string_view all = word.text;
        if (add_all(all)) return {std::move(found_), start_of(all, editor)};
        // pi and the x of the curve need no space behind them: 2pi radius, xsqrt(2).
        for (std::size_t i = 1; i < all.size(); ++i) {
            if (expr::is_continuation_byte(all[i]) || !is_pi_or_parameter(all.substr(0, i))) {
                continue;
            }
            after_operand_ = true;
            after_space_ = false;
            if (add_all(all.substr(i))) return {std::move(found_), start_of(all.substr(i), editor)};
        }
        return {};
    }

  private:
    const std::string& parameter() const { return sheet_->lines()[line_].parameter; }

    bool is_pi_or_parameter(std::string_view word) const {
        return std::ranges::all_of(meanings(word, names_, parameter()), [](const Symbol& symbol) {
            return symbol.meaning == Meaning::Parameter ||
                   (symbol.meaning == Meaning::Constant && symbol.builtin->id == expr::Builtin::Pi);
        });
    }

    // Returns whether there are any.
    bool add_all(std::string_view word) {
        if (!has_two_letters(word)) return false;
        const bool unknown =
            std::ranges::any_of(meanings(word, names_, parameter()), [](const Symbol& symbol) {
                return symbol.token.kind == TokenKind::Word && symbol.meaning == Meaning::Unknown;
            });
        if (!unknown) return false;
        for (const bool any_case : {false, true}) {
            add(word, parameter(), any_case, {.detail = ""}, false);
            for (const std::string& name : columns_) {
                add(word, name, any_case, {.detail = "Column"}, false);
            }
            for (std::size_t i = 0; i < sheet_->lines().size(); ++i) {
                const Line& line = sheet_->lines()[i];
                const bool point = line.kind == LineKind::Points;
                if (i == line_ || point) continue;
                add(word, line.name, any_case, {.detail = detail(i), .line = i},
                    defines_function(line.name));
                for (std::size_t k = 0; k < std::min(line.letters.size(), line.rows.size()); ++k) {
                    add(word, line.letters[k], any_case,
                        {.detail = line.rows[k].copies.at(0), .line = i}, false);
                }
            }
        }
        for (const KnownName& known : kKnownNames) {
            if (starts_with_any_case(known.typed, word)) {
                add(word, known.typed, known.takes_parentheses,
                    {.name = std::string(known.shown), .detail = std::string(known.detail)});
            }
        }
        if (after_operand_ && starts_with_any_case(kDegrees, word)) {
            add(word, "°", false, {.name = "°", .detail = "Degrees, as in 30°"});
        }
        return !found_.empty();
    }

    bool defines_function(const std::string& name) const {
        return sheet_->names().functions.contains(name);
    }

    // A name of the sheet, or of a column.
    void add(std::string_view word, const std::string& name, bool any_case, Completion found,
             bool is_function) {
        if (any_case ? !starts_with_any_case(name, word) : !name.starts_with(word)) return;
        if (name == word) return;  // its line is not finished
        found.name = shown_name(name);
        if (std::ranges::contains(found_, found.name, &Completion::name)) return;
        add(word, name, is_function, std::move(found));
    }

    void add(std::string_view word, std::string_view typed, bool is_function, Completion found) {
        if (found_.size() == kMost) return;
        if (typed.starts_with(word)) {
            typed.remove_prefix(word.size());
            found.keys = keys_of(typed);
        } else {
            found.erase = keys_of(word).size();
            found.keys = keys_of(typed);
            if (after_space_ && typed != "°") found.keys.insert(found.keys.begin(), " ");
        }
        if (is_function && !called_) {
            found.keys.emplace_back("(");
            // A ( takes all that is behind it. That is not meant here: in ra+1, it is ratio()+1.
            if (!at_end_) found.keys.emplace_back(")");
            found.step_back = !at_end_;
        }
        found_.push_back(std::move(found));
    }

    // What a line defines: the value of a variable, exact if it is known, or what a function is, as
    // it is typed.
    std::string detail(std::size_t line) const {
        const Line& defined = sheet_->lines()[line];
        if (!defined.value && !defined.has_curve()) return "";
        if (defined.value && !defined.copies.empty()) return defined.copies[0];
        std::string_view text = defined.text;
        const std::size_t equals = text.find('=');
        if (equals == std::string_view::npos) return "";
        text.remove_prefix(equals + 1);
        text.remove_prefix(std::min(text.find_first_not_of(' '), text.size()));
        return std::string(text);
    }

    const Sheet* sheet_;
    std::size_t line_;
    Names names_;                       // that the line can use
    std::vector<std::string> columns_;  // some of those are the names of columns
    bool called_ = false;               // a ( follows the cursor
    bool at_end_ = true;                // nothing follows it
    bool after_operand_ = false;        // a 30 is before the word
    bool after_space_ = false;          // a space is before the word
    std::vector<Completion> found_;
};

}  // namespace

Completions completions(const Sheet& sheet, std::size_t line, const Editor& editor) {
    if (line >= sheet.lines().size()) return {};
    return Finder(sheet, line).find(editor);
}

bool complete(Editor& editor, const Completion& completion) {
    Editor changed = editor;
    for (std::size_t i = 0; i < completion.erase; ++i) changed.erase();
    for (const std::string& key : completion.keys) {
        if (!changed.type(key)) return false;
    }
    if (completion.step_back) changed.move(false);
    editor = std::move(changed);
    return true;
}

}  // namespace calc::sheet
