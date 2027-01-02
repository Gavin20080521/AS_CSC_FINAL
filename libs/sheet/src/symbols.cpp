#include "symbols.hpp"

#include <algorithm>
#include <limits>
#include <optional>
#include <string>
#include <utility>

#include "calc/expr/limits.hpp"
#include "calc/expr/number.hpp"
#include "calc/expr/utf8.hpp"
#include "calc/sheet/complex.hpp"
#include "names.hpp"
#include "probability.hpp"

namespace calc::sheet {
namespace {

using expr::Builtin;

bool is_digit(char byte) { return byte >= '0' && byte <= '9'; }

std::size_t count_letters(std::string_view text) {
    return static_cast<std::size_t>(
        std::ranges::count_if(text, [](char byte) { return !expr::is_continuation_byte(byte); }));
}

// Whether a name is one letter, maybe with digits after it: x, t, θ, x1. The x of dx.
bool is_one_letter(std::string_view name) {
    if (name.empty() || is_digit(name[0]) || name[0] == '_') return false;
    return std::ranges::all_of(name.substr(expr::decode_utf8(name, 0).length), is_digit);
}

// The part of a word from `begin` on. It is where it is in the line, unless the line has a
// character that is not the plain one, such as ｘ: then every part is where the word is.
Token part_of(const Token& word, std::size_t begin, std::size_t length) {
    Token part = word;
    part.text = word.text.substr(begin, length);
    part.space = begin == 0 && word.space;
    if (word.to - word.from == word.text.size()) {
        part.from = word.from + begin;
        part.to = part.from + length;
    }
    return part;
}

// Whether a T with this meaning has no value, so that it can be the one of A^T.
bool can_transpose(Meaning meaning) {
    return meaning == Meaning::Unknown || meaning == Meaning::Parameter;
}

// ---- Names ----

// Finds out what the words of an expression mean.
class NameFinder {
  public:
    NameFinder(const Names& names, std::string_view parameter)
        : names_(&names), parameter_(parameter) {}

    std::vector<Symbol> symbols_of(std::span<const Token> tokens) {
        columns_are_known_ = calls_function_of_list(tokens);
        std::vector<Symbol> symbols;
        std::vector<RandomPlace> randoms;  // the X of each P(X < 3) and E(X)
        for (std::size_t i = 0; i < tokens.size(); ++i) {
            const Token& token = tokens[i];
            const std::size_t first = symbols.size();
            const auto random = std::ranges::find(randoms, i, &RandomPlace::token);
            RandomPlace x;
            if (token.kind != TokenKind::Word) {
                symbols.push_back({token});
            } else if (random != randoms.end()) {
                symbols.push_back({token, Meaning::Random});
                symbols.back().random = random->name;
            } else if (const auto probability = probability_at(tokens, i)) {
                const std::size_t before =
                    token.text.size() - probability->letters;  // n of nP(X<3)
                if (before > 0) add_word(part_of(token, 0, before), false, symbols);
                symbols.push_back(
                    {part_of(token, before, probability->letters), Meaning::Probability});
                if (auto found = random_in(tokens, *probability, *names_)) {
                    randoms.push_back(std::move(*found));
                }
            } else if (const auto moment = moment_at(tokens, i, *names_, x)) {
                symbols.push_back(
                    {.token = token, .meaning = Meaning::Special, .special = &special(*moment)});
                randoms.push_back(std::move(x));
            } else if (const auto* const distribution = distribution_at(tokens, i, *names_)) {
                symbols.push_back({token, Meaning::Distribution});
                if (is_same_in_any_case(token.text, distribution->name)) {  // Exp for exp
                    symbols.back().token.text = distribution->name;
                }
            } else if (add_choice(tokens, i, symbols)) {
                // 10 nCr 3
            } else if (token.text == "int") {  // ∫, which no line can define
                symbols.push_back({token, Meaning::Integral});
            } else {
                // Only a function can come before a (, so there f is f even if f is also the name
                // of the parameter. A ' belongs to a function too.
                const TokenKind behind = tokens[i + 1].kind;  // End is the last
                const bool called = behind == TokenKind::Open || behind == TokenKind::Prime ||
                                    is_called_bare(token, behind);
                const bool raised = i > 1 && tokens[i - 1].kind == TokenKind::Caret &&
                                    tokens[i - 2].kind != TokenKind::Number;
                const std::size_t own = raised ? transposing_letters(token.text) : 0;
                if (own > 0) add_word(part_of(token, 0, own), false, symbols);
                add_word(own > 0 ? part_of(token, own, token.text.size() - own) : token, called,
                         symbols, behind == TokenKind::Caret);
                if (add_decimals(symbols, first, tokens[i + 1])) ++i;
            }
            for (std::size_t k = first; k < symbols.size(); ++k) symbols[k].source = i;
        }
        return symbols;
    }

    // Adds the symbols of one word. `called` says whether a ( or a ' follows it, and `raised`
    // whether a ^ does.
    void add_word(const Token& word, bool called, std::vector<Symbol>& symbols,
                  bool raised = false) const {
        const Symbol whole = symbol(word, called);
        if (whole.meaning != Meaning::Unknown) {
            symbols.push_back(whole);
            return;
        }
        if (const expr::BuiltinInfo* builtin = find_known_name(word.text, true)) {  // Sin, PI
            Token token = word;
            token.text = builtin->name;
            symbols.push_back(symbol(token, called));
            return;
        }
        const SpecialFunction* const special = find_special(word.text);  // NormalCDF, Re, dim
        const bool is_function =
            special != nullptr && (!can_be_variable(special->id) ||
                                   function_with_free_name(word.text, called) != nullptr);
        // Re(z) is the real part of z, also if R has a value.
        const std::vector<std::size_t> lengths =
            is_function && called ? std::vector<std::size_t>{} : cut(word.text, called, raised);
        if (lengths.empty()) {
            symbols.push_back(whole);
            if (is_function) {
                symbols.back().meaning = Meaning::Special;
                symbols.back().special = special;
                // Var stays as it is, because it can still become the one of Var(X).
                if (word.text != "Var") symbols.back().token.text = special->name;
            }
            return;
        }
        std::size_t begin = 0;
        for (const std::size_t length : lengths) {
            Token token = part_of(word, begin, length);
            begin += length;
            if (is_digit(token.text[0])) {  // the 2 of sin2x
                token.kind = TokenKind::Number;
                token.value = expr::parse_exact(token.text).value_or(0);
                symbols.push_back({token});
            } else {
                symbols.push_back(symbol(token, called && begin == word.text.size()));
            }
        }
    }

  private:
    // Whether this is the det of det A or of det [2, 1; 1, -1], or the arg of arg z: textbooks
    // write these without parentheses.
    bool is_called_bare(const Token& word, TokenKind behind) const {
        const SpecialFunction* const function = find_special(word.text);
        return (behind == TokenKind::Word || behind == TokenKind::Number ||
                behind == TokenKind::OpenBracket) &&
               function != nullptr && function->name == word.text &&
               is_written_bare(function->id) && !names_->variables.contains(word.text) &&
               !names_->columns.contains(word.text);
    }

    // How long the T at the start of a word right after a ^ is: 1 for the TA of A^TA, if there is
    // an A but neither a T with a value nor a TA. Or 0.
    std::size_t transposing_letters(std::string_view word) const {
        const bool starts = word.size() > kTransposed.size() && word.starts_with(kTransposed);
        if (!starts || !names_->variables.contains(word.substr(kTransposed.size()))) return 0;
        const auto meaning_of = [this](std::string_view name) {
            return symbol({TokenKind::Word, std::string(name)}, false).meaning;
        };
        return meaning_of(word) == Meaning::Unknown && can_transpose(meaning_of(kTransposed))
                   ? kTransposed.size()
                   : 0;
    }

    // ---- 10 nCr 3 ----

    // Whether a word is a number: x, π, or the k of a function f(k), but no function.
    bool is_value(std::string_view word) const {
        switch (symbol({TokenKind::Word, std::string(word)}, false).meaning) {
            case Meaning::Variable:
            case Meaning::Parameter:
            case Meaning::Constant:
            case Meaning::Ans:
                return true;
            default:
                return false;
        }
    }
    static bool is_digits(std::string_view word) {
        return !word.empty() && std::ranges::all_of(word, is_digit);
    }

    // Whether the symbols end with something that can be the 10 of 10 nCr 3.
    static bool ends_with_value(const std::vector<Symbol>& symbols) {
        if (symbols.empty()) return false;
        switch (symbols.back().token.kind) {
            case TokenKind::Number:
            case TokenKind::Close:
            case TokenKind::CloseBracket:
            case TokenKind::Factorial:
                return true;
            case TokenKind::Word:
                switch (symbols.back().meaning) {
                    case Meaning::Unknown:
                    case Meaning::Variable:
                    case Meaning::Parameter:
                    case Meaning::Constant:
                    case Meaning::Ans:
                        return true;
                    default:
                        return false;
                }
            default:
                return false;
        }
    }

    // Whether the ( at tokens[open] has a comma right inside it, as that of nCr(10, 3) has.
    static bool has_comma(std::span<const Token> tokens, std::size_t open) {
        int depth = 0;
        for (std::size_t k = open; tokens[k].kind != TokenKind::End; ++k) {
            if (opens(tokens[k].kind)) ++depth;
            if (closes(tokens[k].kind) && --depth == 0) return false;
            if (depth == 1 && tokens[k].kind == TokenKind::Comma) return true;
        }
        return false;
    }

    // Adds the symbols of a word with an nCr or nPr in it: that of 10 nCr 3 or nCr(10, 3), and also
    // 10C3, 10 C 3 and nCk, if nothing in the sheet is called C or C3. Returns false for others.
    bool add_choice(std::span<const Token> tokens, std::size_t i,
                    std::vector<Symbol>& symbols) const {
        const Token& word = tokens[i];
        const std::string_view text = word.text;
        if (symbol(word, false).meaning != Meaning::Unknown &&
            symbol(word, false).meaning != Meaning::Special) {
            return false;
        }
        const auto add = [&](std::size_t begin, std::size_t length, SpecialId id, Meaning meaning) {
            Symbol choice{part_of(word, begin, length), meaning};
            choice.special = find_special(id == SpecialId::Combinations ? "nCr" : "nPr");
            choice.token.text = choice.special->name;
            symbols.push_back(std::move(choice));
        };
        const auto add_rest = [&](std::size_t begin) {  // the 3 of nCr3, or the k of nCk
            if (begin == text.size()) return;
            const Token rest = part_of(word, begin, text.size() - begin);
            if (is_digits(rest.text)) {
                symbols.push_back({rest});
                symbols.back().token.kind = TokenKind::Number;
                symbols.back().token.value = expr::parse_exact(rest.text).value_or(0);
            } else {
                add_word(rest, false, symbols);
            }
        };
        const TokenKind behind = tokens[i + 1].kind;
        // nCr, also in a word such as nCr3
        const SpecialFunction* const whole = find_special(text);
        const bool is_choice = whole != nullptr && (whole->id == SpecialId::Combinations ||
                                                    whole->id == SpecialId::Permutations);
        if (is_choice || text.starts_with("nCr") || text.starts_with("nPr")) {
            const SpecialId id = is_choice                ? whole->id
                                 : text.starts_with("nC") ? SpecialId::Combinations
                                                          : SpecialId::Permutations;
            if (is_choice && text != whole->name && !cut(text, false, false).empty()) return false;
            const std::string_view rest = text.substr(3);
            if (!rest.empty() && !is_digits(rest) && !is_value(rest)) return false;
            const bool called = rest.empty() && behind == TokenKind::Open;
            const bool between = ends_with_value(symbols) && !(called && has_comma(tokens, i + 1));
            // n C r, if both are numbers of the sheet
            if (!between && !called && rest.empty() && is_value(text.substr(0, 1)) &&
                is_value(text.substr(2))) {
                symbols.push_back(symbol(part_of(word, 0, 1), false));
                add(1, 1, id, Meaning::Choice);
                add_rest(2);
                return true;
            }
            add(0, 3, id, between ? Meaning::Choice : Meaning::Special);
            add_rest(3);
            return true;
        }
        // 10C3 and nCk
        for (std::size_t c = 0; c < text.size(); ++c) {
            if ((text[c] != 'C' && text[c] != 'P') || is_value(text.substr(c, 1))) continue;
            const std::string_view before = text.substr(0, c);
            const std::string_view after = text.substr(c + 1);
            const Token& next = tokens[i + 1];
            const bool has_k = after.empty()
                                   ? next.kind == TokenKind::Number ||
                                         (next.kind == TokenKind::Word && is_value(next.text))
                                   : is_digits(after) || is_value(after);
            // Not in 1/C1 + 1/C2, and not behind a letter that no line defines.
            const bool has_n = before.empty() ? ends_with_value(symbols) &&
                                                    (symbols.back().token.kind != TokenKind::Word ||
                                                     symbols.back().meaning != Meaning::Unknown)
                                              : is_value(before);
            if (!has_k || !has_n) continue;
            if (!before.empty()) symbols.push_back(symbol(part_of(word, 0, c), false));
            add(c, 1, text[c] == 'C' ? SpecialId::Combinations : SpecialId::Permutations,
                Meaning::Choice);
            add_rest(c + 1);
            return true;
        }
        return false;
    }

    // Whether there is a function of lists in the line, as in sum(vt). Then the names of columns
    // mean something in it.
    bool calls_function_of_list(std::span<const Token> tokens) const {
        if (names_->columns.empty()) return false;
        for (std::size_t i = 0; i + 1 < tokens.size(); ++i) {
            if (tokens[i].kind != TokenKind::Word || tokens[i + 1].kind != TokenKind::Open)
                continue;
            const std::string_view word = tokens[i].text;
            for (std::size_t at = 0; at < word.size(); ++at) {  // the mean of 2amean(v) too
                const SpecialFunction* const function = find_special(word.substr(at));
                if (function != nullptr && takes_list(function->id)) return true;
            }
        }
        return false;
    }

    // The function with this name, if it is one that a sheet can use too, such as mean and re; or
    // null. In mean(v) it is one also where mean is a name of the sheet, as in mean = mean(v); but
    // Q1(a + b) is a product if the sheet has a Q1. Without a (, Q1 and re are more likely names
    // that are not defined yet, and so is whatever is a column. Before the ( is typed, dim can
    // still become dimension, and Sum Summer.
    const SpecialFunction* function_with_free_name(std::string_view name, bool called) const {
        const SpecialFunction* const function = find_special(name);
        if (function == nullptr || !can_be_variable(function->id)) return nullptr;
        if (!called && function->name != name) return nullptr;
        const bool any_name = can_be_any_name(function->id);
        if (called) return any_name && names_->variables.contains(name) ? nullptr : function;
        return any_name || names_->columns.contains(name) ? nullptr : function;
    }

    // Whether this is the i of 3 + 4i.
    bool is_imaginary_unit(std::string_view name) const {
        return name == kImaginaryUnit && names_->imaginary && !names_->columns.contains(name);
    }

    Symbol symbol(const Token& token, bool called) const {
        if (called && names_->functions.contains(token.text)) return {token, Meaning::Function};
        if (called) {
            const SpecialFunction* const function = function_with_free_name(token.text, true);
            if (function != nullptr && function->name == token.text) {
                return {.token = token, .meaning = Meaning::Special, .special = function};
            }
        }
        if (token.text == parameter_) return {token, Meaning::Parameter};
        if (called && names_->y && token.text == "y") return {token, Meaning::Function};
        if (names_->variables.contains(token.text)) return {token, Meaning::Variable};
        // The v of mean(v), and that of v - v(t) where a line fits v(t) to the column v.
        const bool function = names_->functions.contains(token.text);
        if ((columns_are_known_ || function) && names_->columns.contains(token.text)) {
            return {token, Meaning::Variable};
        }
        if (function) return {token, Meaning::Function};
        if (names_->randoms.contains(token.text)) {
            return {.token = token, .meaning = Meaning::Random, .random = token.text};
        }
        if (is_imaginary_unit(token.text)) return {token, Meaning::Imaginary};
        const expr::BuiltinInfo* builtin = find_known_name(token.text);
        if (builtin == nullptr) {
            const SpecialFunction* const special = find_special(token.text);
            if (special == nullptr || special->name != token.text ||
                (can_be_variable(special->id) && !function_with_free_name(token.text, called))) {
                return {token, Meaning::Unknown};
            }
            return {.token = token, .meaning = Meaning::Special, .special = special};
        }
        if (builtin->id == Builtin::Ans) return {token, Meaning::Ans, builtin};
        return {token, builtin->arguments == 0 ? Meaning::Constant : Meaning::Builtin, builtin};
    }

    // sin2.5 is the word sin2 and the number .5: makes one number of the digits. Returns whether it
    // did.
    static bool add_decimals(std::vector<Symbol>& symbols, std::size_t first, const Token& next) {
        if (symbols.size() < first + 2 || next.kind != TokenKind::Number || next.space ||
            next.text[0] != '.') {
            return false;
        }
        Token& digits = symbols.back().token;
        if (digits.kind != TokenKind::Number) return false;
        const std::optional<double> value = expr::parse_exact(digits.text + next.text);
        if (!value) return false;
        digits.text += next.text;
        digits.value = *value;
        digits.to = next.to;
        return true;
    }

    // Cuts a word into as few names as possible: xsinx into x, sin and x. One letter that is no
    // name yet can be left over: mx is m and x, also when nothing defines m. Greek letters and
    // letters with digits are names too: rtheta is r and θ, and v0t is v0 and t. Digits right after
    // a function or pi are a number: sin2x is sin, 2 and x. ae^x is a times e^x. Returns how long
    // each symbol is, or nothing if the word is not made of names.
    std::vector<std::size_t> cut(std::string_view word, bool called, bool raised) const {
        constexpr std::size_t kLongest = 64;      // bytes of one name
        constexpr std::size_t kLeftOver = 10000;  // the cost of a letter that is no name
        constexpr std::size_t kNever = std::numeric_limits<std::size_t>::max();
        const std::size_t size = word.size();
        if (called && word == "lim") return {};  // a limit, and not l times im(…)
        const auto meaning = [&](std::size_t begin, std::size_t length) {
            const Token part{TokenKind::Word, std::string(word.substr(begin, length))};
            const bool is_called = called && begin + length == size;
            const Symbol found = symbol(part, is_called);
            // xmax is most likely a name, and only xmax(…) is x times max(…).
            const bool alone = found.special != nullptr && can_be_variable(found.special->id);
            return alone && !is_called ? Meaning::Unknown : found.meaning;
        };
        std::vector<std::size_t> cost(size + 1, kNever);  // from here to the end: 1 for each name
        std::vector<std::size_t> first(size + 1, 0);      // the length of the first symbol
        std::vector<std::size_t> digits(size + 1, 0);     // the length of the number after it
        cost[size] = 0;
        for (std::size_t i = size; i-- > 0;) {
            const std::size_t single = letter_with_digits(word, i);
            for (std::size_t length = std::min(size - i, kLongest); length > 0; --length) {
                const std::size_t number = digits_after_name(word, i, length, called);
                const std::size_t rest = cost[i + length + number];
                if (rest == kNever) continue;
                const Meaning found = meaning(i, length);
                const bool is_last = i + length == size;
                const bool is_name = found == Meaning::Unknown
                                         ? looks_like_name(word.substr(i, length), single)
                                         : found != Meaning::Function || is_last;
                if (!is_name && length != single) continue;
                const std::size_t total = rest + (is_name ? 1 : kLeftOver);
                if (total >= cost[i]) continue;
                cost[i] = total;
                first[i] = length;
                digits[i] = number;
            }
        }
        if (cost[0] == kNever || cost[0] >= 2 * kLeftOver) return {};

        std::vector<std::size_t> lengths;
        // Whether x, a variable, pi, θ, v0 or a number is in the word; or an i before the letter,
        // as in e^(it). vi can be a name, but bi is the one of a + bi.
        bool next_to_value = word == "bi";
        Meaning last = Meaning::Unknown;
        for (std::size_t i = 0; i < size; i += first[i] + digits[i]) {
            last = meaning(i, first[i]);
            const std::string_view part = word.substr(i, first[i]);
            const bool power_of_e =
                raised && part == "e" && last == Meaning::Constant && i + 1 == size;
            next_to_value |= last == Meaning::Variable || last == Meaning::Parameter ||
                             part == "pi" || power_of_e || (last == Meaning::Imaginary && i == 0) ||
                             looks_like_name(part, letter_with_digits(word, i));
            lengths.push_back(first[i]);
            if (digits[i] > 0) {
                next_to_value = true;
                lengths.push_back(digits[i]);
            }
        }
        // A letter that is left over must make sense: in mx and in ksin(x), but not in cost, which
        // is not cos(t), and not in max(2).
        const bool calls_function =
            last == Meaning::Function || last == Meaning::Builtin || last == Meaning::Special;
        if (cost[0] >= kLeftOver &&
            (lengths.size() > 3 || !(called ? calls_function : next_to_value))) {
            return {};
        }
        // A longer word of single letters only, such as area, is a name that is not defined, and
        // not a times r times e times a.
        if (count_letters(word) >= 4 && lengths.size() == count_letters(word)) return {};
        return lengths;
    }

    // Whether a part of a word is θ, typed as theta, or a letter with digits, such as v0. `single`
    // is how long the letter that it starts with is, with its digits.
    static bool looks_like_name(std::string_view part, std::size_t single) {
        return (part.size() == single && is_digit(part.back())) ||
               !parts_of_name(part).greek.empty();
    }

    // How long the letter at word[i] is, with the digits after it: 2 for v0. 0 if there is none.
    static std::size_t letter_with_digits(std::string_view word, std::size_t i) {
        if (is_digit(word[i]) || word[i] == '_' || expr::is_continuation_byte(word[i])) return 0;
        std::size_t end = i + 1;
        while (end < word.size() && expr::is_continuation_byte(word[end])) ++end;
        while (end < word.size() && is_digit(word[end])) ++end;
        return end - i;
    }

    // How many digits are after the function in word[i, i + length): 1 for the sin of sin2x. Not
    // after log, because log2 can also be the logarithm with base 2; and not in sin2(x), which can
    // also be sin²(x), but √2(x+1) is clear. Also after pi, but not after e: e1 can be a name.
    static std::size_t digits_after_name(std::string_view word, std::size_t i, std::size_t length,
                                         bool called) {
        std::size_t end = i + length;
        while (end < word.size() && is_digit(word[end])) ++end;
        const std::size_t count = end - i - length;
        if (count == 0) return 0;
        const expr::BuiltinInfo* known = find_known_name(word.substr(i, length));
        if (known != nullptr && known->id == Builtin::Pi) return count;
        if (known == nullptr || known->arguments != 1 || known->id == Builtin::Log ||
            (called && end == word.size() && !is_drawn_as_sign(*known))) {
            return 0;
        }
        return count;
    }

    const Names* names_;
    std::string_view parameter_;
    bool columns_are_known_ = false;
};

// ---- The dx of an integral ----

bool is_integral(const Symbol& symbol) {
    return symbol.token.kind == TokenKind::Integral ||
           (symbol.token.kind == TokenKind::Word && symbol.meaning == Meaning::Integral);
}

// The ) for the ( at `open`, or End.
std::size_t closing_of(std::span<const Symbol> symbols, std::size_t open) {
    int depth = 0;
    std::size_t k = open;
    for (; symbols[k].token.kind != TokenKind::End; ++k) {
        if (opens(symbols[k].token.kind)) ++depth;
        if (closes(symbols[k].token.kind) && --depth == 0) break;
    }
    return k;
}

// The first comma that is right inside the ( at `open`, or else the symbol that closes it.
std::size_t first_comma(const std::vector<Symbol>& symbols, std::size_t open) {
    int depth = 0;
    std::size_t k = open;
    for (; symbols[k].token.kind != TokenKind::End; ++k) {
        const TokenKind kind = symbols[k].token.kind;
        if (opens(kind)) ++depth;
        if (closes(kind)) --depth;
        if (depth == 0 || (depth == 1 && kind == TokenKind::Comma)) break;
    }
    return k;
}

// Makes a word that ends with a d and one letter, such as xdt, into x, d and t. Does nothing with
// other words.
void split_differential(std::vector<Symbol>& symbols, std::size_t word, const NameFinder& finder) {
    const Symbol whole = symbols[word];
    const std::string& text = whole.token.text;
    std::size_t d = text.rfind('d');
    while (d != std::string::npos && !is_one_letter(std::string_view(text).substr(d + 1))) {
        d = d == 0 ? std::string::npos : text.rfind('d', d - 1);
    }
    if (d == std::string::npos || (d > 0 && whole.meaning != Meaning::Unknown)) return;
    std::vector<Symbol> parts;
    if (d > 0) finder.add_word(part_of(whole.token, 0, d), false, parts);
    parts.push_back({part_of(whole.token, d, 1), Meaning::Differential});
    parts.push_back({part_of(whole.token, d + 1, text.size() - d - 1), Meaning::Differential});
    for (Symbol& part : parts) part.source = whole.source;
    const auto at = symbols.erase(symbols.begin() + static_cast<std::ptrdiff_t>(word));
    symbols.insert(at, parts.begin(), parts.end());
}

// Finds the dx or dt of each integral, which says what it is over: at the end of what is
// integrated, as in ∫(x^2 dx, 0, 1), or after the ), as in ∫(x^2, 0, 1) dx.
void mark_differentials(std::vector<Symbol>& symbols, const NameFinder& finder) {
    for (std::size_t i = 0; i + 1 < symbols.size(); ++i) {
        if (!is_integral(symbols[i]) || symbols[i + 1].token.kind != TokenKind::Open) continue;
        const std::size_t inside = i + 2;
        const std::size_t end = first_comma(symbols, i + 1);
        if (end > inside && symbols[end - 1].token.kind == TokenKind::Word) {
            if (end - 1 > inside && symbols[end - 2].token.kind == TokenKind::Word &&
                symbols[end - 2].token.text == "d" && is_one_letter(symbols[end - 1].token.text)) {
                symbols[end - 2].meaning = Meaning::Differential;  // dx, cut into d and x; or d x
                symbols[end - 1].meaning = Meaning::Differential;
            } else {  // a word that could not be cut into names: dt, or tdt for t·dt
                split_differential(symbols, end - 1, finder);
            }
        }

        const std::size_t after = closing_of(symbols, i + 1) + 1;
        if (after >= symbols.size() || symbols[after].token.kind != TokenKind::Word) continue;
        const std::size_t source = symbols[after].source;
        std::size_t last = after;
        while (symbols[last + 1].token.kind == TokenKind::Word &&
               symbols[last + 1].source == source) {
            ++last;
        }
        // Not a name of the sheet, such as dx = 0.1; but d x, if d is one.
        if (last == after && symbols[after].meaning == Meaning::Unknown &&
            symbols[after].token.text.starts_with('d') &&
            is_one_letter(std::string_view(symbols[after].token.text).substr(1))) {
            split_differential(symbols, after, finder);
        } else if (last == after + 1 && symbols[after].token.text == "d" &&
                   is_one_letter(symbols[last].token.text)) {
            symbols[after].meaning = Meaning::Differential;
            symbols[last].meaning = Meaning::Differential;
        }
    }
}

// ---- How far denominators, exponents and roots go ----

// Reads the symbols as the parser does (reader.cpp), but only to find out where each denominator,
// exponent and root ends. It also gets through what the parser cannot read, such as 1/(x+)2a, so
// that a line can be drawn while it is typed.
class EndFinder {
  public:
    explicit EndFinder(std::vector<Symbol>& symbols) : symbols_(&symbols) {}

    void find() {
        while (kind() != TokenKind::End) {
            read_sum();
            if (kind() != TokenKind::End) ++next_;  // an =, or a sign that cannot be here
        }
        if (too_deep_) {  // nothing more is known than that each takes one factor
            for (Symbol& symbol : *symbols_) symbol.end = 0;
        }
    }

  private:
    // What was just read.
    struct Factor {
        bool number = true;        // without a name: 2, π, √2 and ln(2), but not x and not f(2)
        bool parentheses = false;  // (x+1), and nothing else
    };

    Symbol& symbol() { return (*symbols_)[next_]; }
    const Symbol& symbol() const { return (*symbols_)[next_]; }
    TokenKind kind() const { return symbol().token.kind; }

    // These return whether what they read is a number, as in Factor.
    bool read_sum() {
        bool number = read_product();
        while (kind() == TokenKind::Plus || kind() == TokenKind::Minus) {
            ++next_;
            number = read_product() && number;
        }
        return number;
    }

    bool read_product() {
        bool number = with_choices(read_signed_factor()).number;
        while (true) {
            if (kind() == TokenKind::Times) {
                if ((*symbols_)[next_ + 1].is_differential()) return number;
                ++next_;
                number = with_choices(read_signed_factor()).number && number;
            } else if (kind() == TokenKind::Divide) {
                const std::size_t line = next_++;
                number = read_denominator(number) && number;
                (*symbols_)[line].end = next_;
            } else if (starts_factor()) {
                number = with_choices(read_factor()).number && number;
            } else {
                return number;
            }
        }
    }

    // `factor`, or 10 nCr 3, whose 10 it is.
    Factor with_choices(Factor factor) {
        while (kind() == TokenKind::Word && symbol().meaning == Meaning::Choice) {
            const std::size_t word = next_++;
            const bool number = read_signed_factor().number;
            (*symbols_)[word].end = next_;
            factor = {factor.number && number, false};
        }
        return factor;
    }

    bool read_denominator(bool number_above) {
        Factor last = with_choices(read_signed_factor());
        if (last.parentheses) return last.number;
        bool number = last.number;
        while (starts_factor() && kind() != TokenKind::Number && !symbol().token.space) {
            if (number_above && number) break;           // 1/2x
            if (last.number && !starts_letter()) break;  // x/2(a+b)
            last = with_choices(read_factor());
            number = number && last.number;
        }
        return number;
    }

    bool read_exponent(bool letters_belong) {
        const Factor first = read_signed_factor();
        bool number = first.number;
        while (letters_belong && !first.parentheses && starts_letter() && !symbol().token.space &&
               !starts_power_of_e()) {
            number = read_factor().number && number;
        }
        return number;
    }

    // What a function without parentheses takes: 2x in sin 2x.
    bool read_argument(bool root) {
        bool number = with_choices(read_signed_factor()).number;
        while (starts_factor() && !ends_argument(root)) {
            number = with_choices(read_factor()).number && number;
        }
        return number;
    }

    Factor read_signed_factor() {
        const bool sign = kind() == TokenKind::Plus || kind() == TokenKind::Minus;
        while (kind() == TokenKind::Plus || kind() == TokenKind::Minus) ++next_;
        Factor factor = read_factor();
        if (sign) factor.parentheses = false;
        return factor;
    }

    // A number, a name, (x+1), a function with what it takes, and so on, with its exponent. Reads
    // nothing if there is none here.
    Factor read_factor() {
        if (depth_ == 2 * expr::kMaxNestingDepth) {
            too_deep_ = true;
            next_ = symbols_->size() - 1;
            return {};
        }
        ++depth_;
        const std::size_t base = next_;
        Factor factor = read_operand();
        while (true) {
            if (next_ > base && can_be_index(*symbols_, next_)) {  // L[2]
                read_inside();
                factor.number = false;
            } else if (kind() == TokenKind::Degree || kind() == TokenKind::Prime ||
                       kind() == TokenKind::Factorial) {
                ++next_;
            } else {
                break;
            }
            factor.parentheses = false;
        }
        if (kind() == TokenKind::Caret) {
            const bool letters_belong = letters_belong_to_exponent(base, factor);
            const std::size_t caret = next_++;
            const bool number = read_exponent(letters_belong);
            (*symbols_)[caret].end = next_;
            factor = {factor.number && number, false};
        }
        --depth_;
        return factor;
    }

    Factor read_operand() {
        switch (kind()) {
            case TokenKind::Number:
                ++next_;
                return {};
            case TokenKind::Open:
            case TokenKind::OpenBracket:
                return {read_inside(), true};
            case TokenKind::Bar:
                return {read_inside()};
            case TokenKind::Root: {
                const std::size_t root = next_++;
                const bool number = kind() == TokenKind::Open ? read_inside() : read_argument(true);
                (*symbols_)[root].end = next_;
                return {number};
            }
            case TokenKind::Integral:
                ++next_;
                if (kind() == TokenKind::Open) read_inside();
                return {false};
            case TokenKind::Word:
                return read_word();
            default:
                return {};  // nothing is here yet
        }
    }

    Factor read_word() {
        const std::size_t word = next_++;
        const Symbol& name = (*symbols_)[word];
        switch (name.meaning) {
            case Meaning::Constant:
                return {};
            case Meaning::Builtin:
                break;
            case Meaning::Special:
                if (opens(kind())) return {read_inside()};
                if (is_written_bare(name.special->id)) {  // det A
                    read_argument(false);
                    (*symbols_)[word].end = next_;
                }
                return {false};
            case Meaning::Function:
            case Meaning::Integral:
            case Meaning::Probability:
            case Meaning::Distribution:
            case Meaning::Unknown:
                while (kind() == TokenKind::Prime) ++next_;
                if (kind() == TokenKind::Open) read_inside();
                return {false};
            default:
                return {false};
        }
        const bool takes_one = name.builtin->arguments == 1;
        const bool raised = takes_one && kind() == TokenKind::Caret;
        if (raised) {  // sin^2 x
            const std::size_t caret = next_++;
            while (kind() == TokenKind::Plus || kind() == TokenKind::Minus) ++next_;
            read_operand();
            (*symbols_)[caret].end = next_;
        }
        if (kind() == TokenKind::Open) return {read_inside()};
        if (!takes_one) return {false};
        const bool number = read_argument(is_root(name) && !raised);  // sqrt^3 x looks like sin^3 x
        (*symbols_)[word].end = next_;
        return {number};
    }

    // What is between ( and ), [ and ], or | and |. The end of the line closes all of them.
    bool read_inside() {
        const TokenKind closing = kind() == TokenKind::Bar    ? TokenKind::Bar
                                  : kind() == TokenKind::Open ? TokenKind::Close
                                                              : TokenKind::CloseBracket;
        const bool outside = std::exchange(in_bars_, closing == TokenKind::Bar);
        ++next_;
        bool number = true;
        while (true) {
            number = read_sum() && number;
            if (kind() == TokenKind::End || kind() == closing) break;
            if (in_bars_ && closes(kind())) break;  // a ( before the |
            if (!symbol().next_row) ++next_;        // a comma, or a sign that cannot be here
        }
        if (kind() == closing) ++next_;
        in_bars_ = outside;
        return number;
    }

    // Whether the next symbol multiplies what was just read, as x does in 2x. A number does so only
    // after a ) or π.
    bool starts_factor() const {
        switch (kind()) {
            case TokenKind::Word:
                return !symbol().is_differential() && symbol().meaning != Meaning::Choice;
            case TokenKind::OpenBracket:
                return !symbol().next_row;
            case TokenKind::Open:
            case TokenKind::Root:
            case TokenKind::Integral:
                return true;
            case TokenKind::Number:
                return next_ > 0 && ends_before_number((*symbols_)[next_ - 1]);
            case TokenKind::Bar:
                return !in_bars_;
            default:
                return false;
        }
    }

    // Whether the next symbol is a name that is not a function: x, a, π or Ans.
    bool starts_letter() const {
        if (kind() != TokenKind::Word) return false;
        switch (symbol().meaning) {
            case Meaning::Variable:
            case Meaning::Parameter:
            case Meaning::Constant:
            case Meaning::Ans:
            case Meaning::Imaginary:
                return true;
            case Meaning::Unknown:
                return !is_called();
            default:
                return false;
        }
    }

    // Whether the next symbol, a name that nothing defines, is used as a function: g(2) or g'(2).
    bool is_called() const {
        const TokenKind after = (*symbols_)[next_ + 1].token.kind;
        return after == TokenKind::Open || after == TokenKind::Prime;
    }

    bool is_e(std::size_t i) const {
        const Symbol& name = (*symbols_)[i];
        return name.meaning == Meaning::Constant && name.builtin->id == Builtin::E;
    }
    bool starts_power_of_e() const {
        return is_e(next_) && (*symbols_)[next_ + 1].token.kind == TokenKind::Caret;
    }

    // Whether the next symbol is not part of what the function before it takes.
    bool ends_argument(bool root) const {
        if (root && symbol().token.space) return true;  // √2 x
        if (kind() == TokenKind::Integral) return true;
        if (is_root(symbol())) return root;  // √2√3, but sin 2√x
        if (kind() != TokenKind::Word) return false;
        switch (symbol().meaning) {
            case Meaning::Builtin:
                return !is_drawn_as_sign(*symbol().builtin);
            case Meaning::Function:
            case Meaning::Integral:
            case Meaning::Special:
            case Meaning::Probability:
                return true;
            case Meaning::Unknown:
                return is_called();
            default:
                return false;
        }
    }

    static bool is_root(const Symbol& symbol) {
        if (symbol.token.kind == TokenKind::Root) return true;
        return symbol.token.kind == TokenKind::Word && symbol.meaning == Meaning::Builtin &&
               is_drawn_as_sign(*symbol.builtin) && symbol.builtin->id != Builtin::Abs;
    }

    // Whether the base that starts at the symbol `base` keeps the letters that come right after its
    // exponent there: e^2x, 2^3x and (1+r)^2t, but not x^2y, and not 3*10^8t.
    bool letters_belong_to_exponent(std::size_t base, const Factor& factor) const {
        const Token& token = (*symbols_)[base].token;
        if (token.kind != TokenKind::Number) {
            return (factor.parentheses && !is_transposing(*symbols_, next_ + 1)) || is_e(base);
        }
        std::size_t exponent = next_ + 1;
        if ((*symbols_)[exponent].token.kind == TokenKind::Minus) ++exponent;
        const bool scientific = token.text == "10" && base >= 2 &&
                                (*symbols_)[base - 1].token.kind == TokenKind::Times &&
                                (*symbols_)[base - 2].token.kind == TokenKind::Number &&
                                (*symbols_)[exponent].token.kind == TokenKind::Number;
        return !scientific;
    }

    std::vector<Symbol>* symbols_;
    std::size_t next_ = 0;
    std::size_t depth_ = 0;
    bool in_bars_ = false;  // whether the next | closes one
    bool too_deep_ = false;
};

// Whether there is a matrix in the [ ] at `open`: [2, 1; 1, -1], [[2, 1], [1, -1]] or
// [[2, 1][1, -1]].
bool has_rows(std::span<const Symbol> symbols, std::size_t open) {
    const std::size_t last = closing_of(symbols, open);
    int depth = 0;
    for (std::size_t k = open; k < last; ++k) {
        const TokenKind kind = symbols[k].token.kind;
        if (opens(kind)) ++depth;
        if (closes(kind)) --depth;
        if (depth == 1 && kind == TokenKind::Semicolon) return true;
    }
    if (symbols[open + 1].token.kind != TokenKind::OpenBracket) return false;
    const std::size_t row_end = closing_of(symbols, open + 1);
    if (row_end >= last) return false;
    const TokenKind behind = symbols[row_end + 1].token.kind;
    return behind == TokenKind::Comma || behind == TokenKind::OpenBracket;
}

// Finds the rows of matrices such as [[2, 1][1, -1]].
void mark_rows(std::vector<Symbol>& symbols) {
    std::vector<bool> rows;   // of the ( and [ that are open, whether it is a row of a matrix
    bool row_before = false;  // whether the last symbol ended a row
    for (std::size_t i = 0; i < symbols.size(); ++i) {
        const TokenKind kind = symbols[i].token.kind;
        bool ends_row = false;
        if (kind == TokenKind::OpenBracket) {
            symbols[i].next_row = row_before;
            const bool first = i > 0 && symbols[i - 1].token.kind == TokenKind::OpenBracket &&
                               !can_be_index(symbols, i - 1);
            rows.push_back(first || row_before);
        } else if (kind == TokenKind::Open) {
            rows.push_back(false);
        } else if (closes(kind) && !rows.empty()) {
            ends_row = kind == TokenKind::CloseBracket && rows.back();
            rows.pop_back();
        }
        row_before = ends_row;
    }
}

}  // namespace

std::vector<Symbol> symbols_of(std::span<const Token> tokens, const Names& names,
                               std::string_view parameter) {
    NameFinder finder(names, parameter);
    std::vector<Symbol> symbols = finder.symbols_of(tokens);
    mark_differentials(symbols, finder);
    mark_rows(symbols);
    EndFinder(symbols).find();
    return symbols;
}

bool ends_before_number(const Symbol& symbol) {
    const TokenKind kind = symbol.token.kind;
    const bool pi = kind == TokenKind::Word && symbol.meaning == Meaning::Constant &&
                    symbol.builtin->id == Builtin::Pi;
    return closes(kind) || kind == TokenKind::Factorial || pi;
}

bool is_transposing(std::span<const Symbol> symbols, std::size_t i) {
    return i > 0 && symbols[i - 1].token.kind == TokenKind::Caret &&
           symbols[i].token.kind == TokenKind::Word && symbols[i].token.text == kTransposed &&
           can_transpose(symbols[i].meaning);
}

bool can_be_index(std::span<const Symbol> symbols, std::size_t i) {
    if (i == 0 || symbols[i].token.kind != TokenKind::OpenBracket || symbols[i].token.space ||
        symbols[i].next_row || has_rows(symbols, i)) {
        return false;
    }
    const Symbol& before = symbols[i - 1];
    if (is_transposing(symbols, i - 1)) return false;
    if (closes(before.token.kind)) return true;
    if (before.token.kind != TokenKind::Word) return false;
    switch (before.meaning) {
        case Meaning::Unknown:
        case Meaning::Variable:
        case Meaning::Parameter:
        case Meaning::Ans:
            return true;
        default:
            return false;
    }
}

bool is_drawn_as_sign(const expr::BuiltinInfo& function) {
    switch (function.id) {
        case Builtin::Sqrt:
        case Builtin::Cbrt:
        case Builtin::Root:
        case Builtin::Abs:
            return true;
        default:
            return false;
    }
}

}  // namespace calc::sheet
