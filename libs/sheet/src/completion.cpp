#include "calc/sheet/completion.hpp"

#include <algorithm>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>

#include "calc/expr/builtins.hpp"
#include "calc/expr/utf8.hpp"
#include "calc/sheet/special.hpp"
#include "names.hpp"
#include "probability.hpp"
#include "symbols.hpp"

namespace calc::sheet {
namespace {

constexpr std::size_t kMost = 5;

// The names that every sheet knows. Those of two letters, such as ln, are typed already when they
// could be in the list.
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
    {"arg", "arg", "Angle, as in arg(1 + i)", true},
    {"conj", "conj", "Conjugate, as in conj(3 + 4i)", true},
    {"real", "real", "Real part, also re(3 + 4i)", true},
    {"imag", "imag", "Imaginary part, also im(3 + 4i)", true},
};
// Those of a TI-84 for distributions, from three letters on: tc is more likely t times c.
constexpr KnownName kOfDistributions[] = {
    {"normalcdf", "normalcdf", "P(a < X < b), normal", true},
    {"normalpdf", "normalpdf", "Height of the normal curve", true},
    {"invNorm", "invNorm", "Its a in P(X < a) = 0.95", true},
    {"binompdf", "binompdf", "P(X = k), binomial", true},
    {"binomcdf", "binomcdf", "P(X ≤ k), binomial", true},
    {"invBinom", "invBinom", "Its k in P(X ≤ k) = 0.9", true},
    {"geometpdf", "geometpdf", "P(X = k), geometric", true},
    {"geometcdf", "geometcdf", "P(X ≤ k), geometric", true},
    {"poissonpdf", "poissonpdf", "P(X = k), Poisson", true},
    {"poissoncdf", "poissoncdf", "P(X ≤ k), Poisson", true},
    {"tcdf", "tcdf", "P(a < T < b), Student’s t", true},
    {"tpdf", "tpdf", "Height of the t curve", true},
    {"invT", "invT", "Its a in P(T < a) = 0.95", true},
    {"chi2cdf", "chi2cdf", "P(a < X < b), chi-squared", true},
    {"chi2pdf", "chi2pdf", "Height of the χ² curve", true},
    {"invChi2", "invChi2", "Its a in P(X < a) = 0.95", true},
    {"Fcdf", "Fcdf", "P(a < X < b), F", true},
    {"Fpdf", "Fpdf", "Height of the F curve", true},
    {"invF", "invF", "Its a in P(X < a) = 0.95", true},
};
// For a random variable X that the sheet has
constexpr KnownName kMoments[] = {
    {"mean", "mean", "Mean, also E(X)", true},
    {"Var", "Var", "Variance, as in Var(X)", true},
    {"stdev", "stdev", "Standard deviation, as in stdev(X)", true},
};
// Of a list, or of a column of a table. Q1 and Q3 have only two letters.
constexpr KnownName kOfLists[] = {
    {"sum", "sum", "Sum of a list", true},
    {"mean", "mean", "Mean of a list", true},
    {"median", "median", "Median of a list", true},
    {"mode", "mode", "What is there most often", true},
    {"stdev", "stdev", "Standard deviation, sample", true},
    {"stdevp", "stdevp", "Standard deviation, population", true},
    {"var", "var", "Variance, sample", true},
    {"varp", "varp", "Variance, population", true},
    {"min", "min", "Smallest, as in min(2, 3)", true},
    {"max", "max", "Largest, as in max(2, 3)", true},
    {"count", "count", "How many numbers there are", true},
    {"prod", "prod", "Product of a list", true},
    {"stats", "stats", "Mean, deviations, quartiles", true},
    {"histogram", "histogram", "Bars, as in histogram(v, 5)", true},
    {"boxplot", "boxplot", "Box plot of a list", true},
};
// Between two numbers, or in front of parentheses with both
constexpr KnownName kChoices[] = {
    {"nCr", "nCr", "Ways to choose, as in 10 nCr 3", true},
    {"nPr", "nPr", "Ways to choose in order, as in 10 nPr 3", true},
};
// Signs that go behind a number
constexpr KnownName kMarks[] = {
    {"degrees", "°", "Degrees, as in 30°", false},
    {"factorial", "!", "Factorial, as in 5!", false},
};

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
            const bool two = item.kind == TypedKind::Fraction || item.kind == TypedKind::Choice;
            const std::size_t last = two ? 1 : 0;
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

// Whether a 30 could be before the word, so that the word can be the ° of 30°, or the nCr of
// 30 nCr 2.
bool can_have_degrees(TokenKind before) {
    return before == TokenKind::Number || before == TokenKind::Word || closes(before) ||
           before == TokenKind::Factorial;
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

        const TypedText text = editor.text_before_caret();
        const std::vector<Token> tokens = all_tokens(text.text, text.added.wholes);
        if (tokens.size() < 2) return {};
        const Token& word = tokens[tokens.size() - 2];
        if (word.kind != TokenKind::Word || word.to != text.text.size()) return {};
        // The name that the line itself defines is a new one.
        if (defines && tokens.size() == 2) return {};
        if (tokens.size() == 4 && tokens[1].kind == TokenKind::Tilde) {  // X ~ Bin
            add_distributions(word.text);
            if (!found_.empty()) return {std::move(found_), start_of(word.text, editor)};
        }
        after_operand_ = tokens.size() > 2 && can_have_degrees(tokens[tokens.size() - 3].kind);
        after_space_ = word.space;
        // 1/v can become 1/v = 1/f - 1/u, which looks for the f.
        const bool is_left = tokens[first_sign(tokens, TokenKind::Equals)].kind == TokenKind::End &&
                             tokens[first_sign(tokens, TokenKind::Tilde)].kind == TokenKind::End;
        if (is_left) {
            for (const Table& table : sheet_->tables()) {
                for (const Column& column : table.columns()) columns_.push_back(column.name);
            }
        }

        const std::string_view all = word.text;
        if (add_all(all)) return {std::move(found_), start_of(all, editor)};
        // pi, i and the x of the curve need no space behind them: 2pi radius, xsqrt(2).
        for (std::size_t i = 1; i < all.size(); ++i) {
            if (expr::is_continuation_byte(all[i]) || !needs_no_space(all.substr(0, i))) {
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

    bool needs_no_space(std::string_view word) const {
        return std::ranges::all_of(meanings(word, names_, parameter()), [](const Symbol& symbol) {
            return symbol.meaning == Meaning::Parameter || symbol.meaning == Meaning::Imaginary ||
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
        for (KnownName choice : kChoices) {
            choice.takes_parentheses = !after_operand_;
            add(word, choice);
        }
        if (!names_.randoms.empty()) {
            for (const KnownName& known : kMoments) add(word, known);
        }
        for (const KnownName& known : kKnownNames) add(word, known);
        for (const KnownName& known : kOfLists) add(word, known);
        if (word.size() > 2) {
            for (const KnownName& known : kOfDistributions) add(word, known);
        }
        for (const KnownName& mark : kMarks) {
            if (!after_operand_ || !starts_with_any_case(mark.typed, word)) continue;
            add(word, mark.shown, false,
                {.name = std::string(mark.shown), .detail = std::string(mark.detail)});
        }
        return !found_.empty();
    }

    // One that every sheet knows. mean and Var can be there already, for a random variable.
    void add(std::string_view word, const KnownName& known) {
        if (!starts_with_any_case(known.typed, word)) return;
        if (std::ranges::any_of(found_, [&known](const Completion& other) {
                return std::ranges::equal(other.name, known.shown, {}, lower, lower);
            })) {
            return;
        }
        add(word, known.typed, known.takes_parentheses,
            {.name = std::string(known.shown), .detail = std::string(known.detail)});
    }

    // N( for the Nor of X ~ Nor, which is not the start of N.
    void add_distributions(std::string_view word) {
        if (!has_two_letters(word)) return;
        for (const DistributionName& known : distribution_names()) {
            if (known.name == word) return;  // Geo is typed already
            if (starts_with_any_case(known.title, word) || starts_with_any_case(known.name, word)) {
                add(word, known.name, true,
                    {.name = std::string(known.shown), .detail = std::string(known.title)});
            }
        }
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
            const bool mark = typed == "°" || typed == "!";
            if (after_space_ && !mark) found.keys.insert(found.keys.begin(), " ");
        }
        if (is_function && !called_) {
            found.keys.emplace_back("(");
            // A ( takes all that is behind it. That is not meant here: in ra+1, it is ratio()+1.
            if (!at_end_) found.keys.emplace_back(")");
            found.step_back = !at_end_;
        }
        found_.push_back(std::move(found));
    }

    // What a line defines: the value of a variable, exact if it is known, or what a function or a
    // list is, as it is typed.
    std::string detail(std::size_t line) const {
        const Line& defined = sheet_->lines()[line];
        const bool number = defined.value || defined.complex;
        if (!number && !defined.has_curve() && !defined.list) return "";
        if (number && !defined.copies.empty()) return defined.copies[0];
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

namespace {

// Whether what is before the cursor is a number, or anything else that can be the 10 of 10 nCr 3.
bool is_behind_value(const Editor& editor) {
    const TypedText text = editor.text_before_caret();
    const std::vector<Token> tokens = all_tokens(text.text, text.added.wholes);
    return tokens.size() > 1 && can_have_degrees(tokens[tokens.size() - 2].kind);
}

// Whether what is selected can go into the parentheses of a function: one value, or for P( ) a
// condition too, and for mean( ) and the like several values.
bool fits_in(std::string_view name, const Editor& editor, const Selection& chosen) {
    const SpecialFunction* const function = find_special(name.substr(0, name.find('(')));
    const bool several = function != nullptr && takes_list(function->id);
    const std::span<const TypedItem> items = row_of(editor, {.way = chosen.way}).items;
    return std::ranges::none_of(
        items.subspan(chosen.first, chosen.last - chosen.first), [&](const TypedItem& item) {
            return item.kind == TypedKind::Dots || item.kind == TypedKind::Wrong ||
                   (item.kind == TypedKind::Comma && !several) ||
                   (item.kind == TypedKind::Relation && name != "P(");
        });
}

// Types a function around `inside`, and goes to a box that is still empty, such as the one for the
// 3 of root(8, 3).
bool type_around(Editor& editor, std::string_view name, const std::string& inside) {
    const std::size_t start = editor.number_of(editor.caret());
    if (!editor.type_name(name)) return false;
    if (name == "∫" && !editor.type("(")) return false;  // to what is integrated
    if (!editor.paste(inside)) return false;
    if (name != "∫" && !editor.type(")")) return false;
    const std::size_t end = editor.number_of(editor.caret());
    for (std::size_t i = start; i < end; ++i) {
        const Place place = editor.place(i);
        if (!place.way.empty() && row_of(editor, place).items.empty()) {
            editor.put_caret(place);
            break;
        }
    }
    return true;
}

}  // namespace

bool type_name(Editor& editor, std::string_view name) {
    Editor changed = editor;
    const bool is_call = name.ends_with('(');
    const std::optional<Selection> chosen = editor.selection();
    if (chosen && chosen->first < chosen->last && (is_call || name == "∫")) {
        changed.erase();
        if (fits_in(name, editor, *chosen)) {
            if (!type_around(changed, name, editor.copy())) return false;
            editor = std::move(changed);
            return true;
        }
    }

    const std::string_view word = is_call ? name.substr(0, name.size() - 1) : name;
    if (is_call && std::ranges::contains(kChoices, word, &KnownName::typed) &&
        is_behind_value(changed)) {
        name = word;  // 10 nCr 3
    }
    // A ( takes all that is behind it. That is not meant here: before +1, it is sin()+1. And the 3
    // of root(8, 3) comes first, as one reads it.
    const bool at_end = changed.caret().at == row_of(changed, changed.caret()).items.size();
    const bool closed = name.ends_with('(') && (!at_end || name == "root(");
    if (!(closed ? type_around(changed, name, "") : changed.type_name(name))) return false;
    editor = std::move(changed);
    return true;
}

bool type_distribution(Editor& editor, const Sheet& sheet, std::size_t line,
                       stats::DistributionKind kind) {
    Editor changed = editor;
    const std::optional<Selection> chosen = editor.selection();
    if (chosen && chosen->first < chosen->last) changed.erase();
    const Place& caret = changed.caret();
    if (!caret.way.empty() || caret.at < changed.row().items.size()) return false;

    const TypedText text = changed.text_before_caret();
    const std::vector<Token> tokens = all_tokens(text.text, text.added.wholes);
    const bool has_tilde = tokens.size() == 3 && tokens[1].kind == TokenKind::Tilde;  // X, ~, End
    if (!has_tilde) {
        const Names& names = sheet.names(line);
        const bool is_empty = tokens.size() == 1;
        const bool is_new = tokens.size() == 2 && tokens[0].kind == TokenKind::Word &&
                            can_be_random(tokens[0].text, names) &&
                            !names.randoms.contains(tokens[0].text);
        if (!is_empty && !is_new) return false;
        if (is_empty) {
            // All of X ~ N(0, 1) was selected: it is still about X.
            const bool was_random =
                line < sheet.lines().size() && sheet.lines()[line].distribution.has_value();
            const std::string name =
                was_random ? sheet.lines()[line].name : sheet.random_name(kind);
            if (!changed.type_name(name)) return false;
        }
        if (!changed.type("~")) return false;
    }
    if (!changed.type_name(std::string(name_of(kind).name) + "(")) return false;
    editor = std::move(changed);
    return true;
}

std::span<const KnownName> known_names() {
    static const std::vector<KnownName> all = [] {
        std::vector<KnownName> names;
        const std::span<const KnownName> parts[] = {kKnownNames, kChoices, kMarks, kOfLists,
                                                    kMoments};
        for (const auto& part : parts) {
            for (const KnownName& name : part) {
                // mean and stdev are those of a list and those of a random variable.
                if (!std::ranges::contains(names, name.typed, &KnownName::typed)) {
                    names.push_back(name);
                }
            }
        }
        return names;
    }();
    return all;
}

}  // namespace calc::sheet
