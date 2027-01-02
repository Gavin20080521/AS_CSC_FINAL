#include "calc/sheet/heading.hpp"

#include <algorithm>
#include <cstddef>
#include <format>
#include <optional>
#include <utility>

#include "calc/expr/utf8.hpp"
#include "calc/sheet/derivative.hpp"
#include "calc/sheet/expression.hpp"
#include "names.hpp"
#include "probability.hpp"

namespace calc::sheet {
namespace {

bool is_digit(char c) { return c >= '0' && c <= '9'; }

std::string_view trimmed(std::string_view text) {
    const std::size_t first = text.find_first_not_of(' ');
    if (first == std::string_view::npos) return {};
    return text.substr(first, text.find_last_not_of(' ') - first + 1);
}

// The text on one line, with ( for （ and so on, so that a unit can be found by its bytes.
std::string plain(std::string_view text) {
    constexpr std::pair<char32_t, char> kPlain[] = {
        {0xFF08, '('}, {0xFF09, ')'}, {0xFF3B, '['}, {0xFF3D, ']'}, {0xFF0F, '/'}, {0xFF1D, '='},
        {0x3000, ' '}, {0xA0, ' '},   {0x202F, ' '}, {0xFEFF, ' '}, {0x3010, '['}, {0x3011, ']'},
    };
    std::string result;
    for (std::size_t i = 0; i < text.size();) {
        const expr::Utf8Char c = expr::decode_utf8(text, i);
        const auto* same =
            std::ranges::find(kPlain, c.code_point, &std::pair<char32_t, char>::first);
        if (c.code_point < 0x20) {
            result += ' ';
        } else if (same != std::end(kPlain)) {
            result += same->second;
        } else {
            result += text.substr(i, c.length);
        }
        i += c.length;
    }
    return std::string(trimmed(result));
}

// ---- Units ----

constexpr std::string_view kUnits[] = {
    "m",   "s",  "g",   "A",    "K",  "mol", "cd",   "N",     "J",    "W",     "V",   "C",
    "F",   "Ω",  "ohm", "ohms", "Hz", "Pa",  "T",    "Wb",    "H",    "S",     "Bq",  "Gy",
    "Sv",  "lm", "lx",  "eV",   "L",  "l",   "bar",  "atm",   "min",  "mins",  "h",   "hr",
    "hrs", "d",  "day", "days", "yr", "yrs", "year", "years", "week", "weeks", "sec", "secs",
    "rad", "sr", "deg", "kat",  "M",  "cal", "px",   "in",    "ft",   "mi",    "lb",  "mph",
    "rpm", "dB", "ppm", "AU",   "ly", "pc",  "arb",  "units", "USD",  "RMB",
};
constexpr std::string_view kPrefixes[] = {"da", "k", "M", "G", "T", "c", "d", "m",
                                          "µ",  "μ", "u", "n", "p", "f", "h"};
// Signs that are a unit without letters, or that are only in units.
constexpr std::string_view kUnitSigns[] = {"°", "%", "‰", "$", "€", "£", "¥", "℃", "℉", "Å"};

bool is_unit_word(std::string_view word) {
    if (std::ranges::contains(kUnits, word)) return true;
    return std::ranges::any_of(kPrefixes, [word](std::string_view prefix) {
        return word.size() > prefix.size() && word.starts_with(prefix) &&
               std::ranges::contains(kUnits, word.substr(prefix.size()));
    });
}

// ---- Names ----

// The fonts for mathematics do not have such letters.
bool is_chinese(char32_t c) { return c >= 0x2E80; }

// Whether the text is one name that a column can have. Not e or sin, which mean something already,
// and nothing in Chinese.
bool is_column_name(std::string_view text) {
    if (text.empty() || is_digit(text[0]) || text[0] == '_' || text.size() > 64) return false;
    for (std::size_t i = 0; i < text.size();) {
        const expr::Utf8Char c = expr::decode_utf8(text, i);
        if (is_chinese(c.code_point)) return false;
        i += c.length;
    }
    const Tokens read = tokenize(text);
    return !read.problem && read.tokens.size() == 2 && read.tokens[0].kind == TokenKind::Word &&
           read.tokens[0].from == 0 && read.tokens[0].to == text.size() &&
           read.tokens[0].text != "int" && find_known_name(text, true) == nullptr;
}

// The name as formulas read it: v0 for v_0 and v₀.
std::string name_of(std::string_view text) { return tokenize(text).tokens.front().text; }

// How much of a formula is known.
struct Known {
    bool readable = false;
    bool all = false;       // each of its names means something
    bool one_name = false;  // it is only a name, or a product that is written like one, as ab
    bool one_number = false;
    bool any = false;        // a name in it means something
    bool only_short = true;  // the names that mean nothing have at most two letters
    bool builtin = false;    // it has a function such as ln
    Uses uses{};

    bool has_names() const {
        return !uses.variables.empty() || !uses.functions.empty() || !uses.randoms.empty();
    }
};

bool has_builtin(const Expression& e) {
    return e.kind == Kind::Builtin || std::ranges::any_of(e.parts, [](const ExpressionPtr& part) {
               return has_builtin(*part);
           });
}

Known known_in(std::string_view text, const Names& names) {
    Known known;
    const Tokens read = tokenize(text);
    if (read.problem || read.tokens.size() < 2) return known;
    const auto expression = read_expression(read.tokens, names, "");
    if (!expression) return known;
    known.readable = true;
    known.uses = uses_of(**expression);
    known.one_name = read.tokens.size() == 2 && read.tokens[0].kind == TokenKind::Word;
    known.one_number = (*expression)->kind == Kind::Number;
    known.all = !known.uses.ans;
    known.builtin = has_builtin(**expression);
    const auto count = [&known](bool defined, std::string_view name) {
        known.all = known.all && defined;
        known.any = known.any || defined;
        if (!defined && shown_name(name).size() > 2) known.only_short = false;
    };
    for (const std::string& name : known.uses.variables) {
        count(names.variables.contains(name), name);
    }
    for (const std::string& name : known.uses.functions) {
        const std::string_view function = split_derivative_name(name).function;
        const bool curve = is_curve_of_y(function) || (names.y && function == "y");
        count(curve || names.functions.contains(function), function);
    }
    for (const std::string& name : known.uses.randoms) {
        count(is_random(name, names), name);
    }
    return known;
}

bool has_operator(std::string_view text) {
    if (text.find_first_of("+*^|'") != std::string_view::npos) return true;
    constexpr std::string_view kOthers[] = {"√", "∛", "∫", "×", "·", "²", "³", "⁻", "−", "′"};
    return std::ranges::any_of(kOthers,
                               [text](std::string_view sign) {
                                   return text.find(sign) != std::string_view::npos;
                               }) ||
           text.find_first_of("-/") != std::string_view::npos;
}

// ---- The parts of a heading ----

// A heading, cut into what the column is and what comes after it.
struct Cut {
    std::string_view quantity{};
    std::string_view note{};
    std::string_view inside{};  // the note without its ( ) or /

    bool operator==(const Cut&) const = default;
};

// t (s), t(s), v [m/s]: cuts off what is in brackets at the end.
std::optional<Cut> cut_brackets(std::string_view text) {
    if (text.empty() || (text.back() != ')' && text.back() != ']')) return std::nullopt;
    int depth = 0;
    std::size_t open = text.size();
    while (open-- > 0) {
        if (text[open] == ')' || text[open] == ']') ++depth;
        if ((text[open] == '(' || text[open] == '[') && --depth == 0) break;
    }
    if (depth != 0) return std::nullopt;
    const std::string_view quantity = trimmed(text.substr(0, open));
    if (quantity.empty() || std::string_view("+-*/^(=,").contains(quantity.back())) {
        return std::nullopt;
    }
    return Cut{quantity, text.substr(open), text.substr(open + 1, text.size() - open - 2)};
}

// Whether the [ ] can be those of L[2] and L[x], and not of v [m/s] or v[m].
bool can_be_place(const Cut& cut) {
    const bool space = cut.quantity.data() + cut.quantity.size() != cut.note.data();
    return cut.note.front() == '[' && !space && !is_unit(cut.inside);
}

// t/s, v / (m/s), v / m s^-1: cuts at the first / behind which there is only a unit.
std::optional<Cut> cut_slash(std::string_view text) {
    int depth = 0;
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '(') ++depth;
        if (text[i] == ')') --depth;
        if (text[i] != '/' || depth != 0 || i == 0) continue;
        const std::string_view after = trimmed(text.substr(i + 1));
        if (!is_unit(after)) continue;
        return Cut{trimmed(text.substr(0, i)), text.substr(i), after};
    }
    return std::nullopt;
}

// "y1 Distance (m)": a name of one letter, maybe with digits or something lowered, and words.
std::optional<Cut> cut_words(std::string_view text) {
    const std::size_t space = text.find(' ');
    if (space == std::string_view::npos) return std::nullopt;
    const std::string_view name = text.substr(0, space);
    if (!is_column_name(name)) return std::nullopt;
    const NameParts parts = parts_of_name(name);
    const std::size_t letter = expr::decode_utf8(parts.main, 0).length;
    if (parts.main.size() != letter && parts.greek.empty()) return std::nullopt;
    return Cut{name, trimmed(text.substr(space)), {}};
}

// The place of the = of p = 1/u, or npos. The = of P(X = x) is not one.
std::size_t equals_in(std::string_view text) {
    int depth = 0;
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '(') ++depth;
        if (text[i] == ')') --depth;
        if (text[i] == '=' && depth <= 0) return i;
    }
    return std::string_view::npos;
}

// The name of the column that a heading says for sure, whatever else the table and the sheet have:
// v, v (m/s), v [any words], v / s, p = 1/u.
std::string sure_name(std::string_view text, bool typed) {
    const std::size_t equals = equals_in(text);
    if (equals != std::string_view::npos) text = trimmed(text.substr(0, equals));
    if (is_column_name(text)) return name_of(text);
    if (const auto cut = cut_brackets(text)) {
        const bool unit = cut->note.front() == '[' || is_unit(cut->inside);
        const bool place = !typed && equals == std::string_view::npos && can_be_place(*cut);
        if (unit && !place && is_column_name(cut->quantity)) return name_of(cut->quantity);
    }
    if (const auto cut = cut_slash(text); cut && is_column_name(cut->quantity)) {
        return name_of(cut->quantity);
    }
    return {};
}

// Whether a name is a sign such as t, θ, v₀ or Ek, and not a word such as Height or 高度.
bool is_sign(const std::string& name) {
    const NameParts parts = parts_of_name(name);
    std::size_t letters = 0;
    for (std::size_t i = 0; i < parts.main.size(); ++letters) {
        const expr::Utf8Char c = expr::decode_utf8(parts.main, i);
        if (is_chinese(c.code_point)) return false;
        i += c.length;
    }
    return !parts.greek.empty() || letters <= 2;
}

// The text as a formula, if it is one and all of its names are signs: t, T^2, 1/u, f(x), P(X = x).
std::optional<Formula> mathematics(std::string_view text) {
    if (is_column_name(text)) {
        const std::string name = name_of(text);
        return is_sign(name) ? std::optional(name_formula(name)) : std::nullopt;
    }
    const Tokens read = tokenize(text);
    if (read.problem || read.tokens.size() < 2) return std::nullopt;
    const auto expression = read_expression(read.tokens, Names{}, "");
    if (!expression) return std::nullopt;
    const Uses uses = uses_of(**expression);
    const auto are_signs = [](const auto& names) { return std::ranges::all_of(names, is_sign); };
    if (uses.variables.empty() && uses.randoms.empty()) return std::nullopt;
    const bool only_signs =
        are_signs(uses.variables) && are_signs(uses.functions) && are_signs(uses.randoms);
    return only_signs ? std::optional(low_formula_of(**expression)) : std::nullopt;
}

Heading named(const Cut& cut) {
    return {.name = name_of(cut.quantity), .note = std::string(cut.note)};
}

}  // namespace

std::string with_raised_digits(std::string_view units) {
    constexpr std::string_view kDigits[] = {"⁰", "¹", "²", "³", "⁴", "⁵", "⁶", "⁷", "⁸", "⁹"};
    constexpr std::string_view kMinus = "−";
    std::string text;
    for (std::size_t i = 0; i < units.size(); ++i) {
        std::size_t digit = i + 1;
        const std::string_view after = units.substr(digit);
        const bool minus = after.starts_with('-') || after.starts_with(kMinus);
        if (minus) digit += after.starts_with('-') ? 1 : kMinus.size();
        if (units[i] != '^' || digit >= units.size() || !is_digit(units[digit])) {
            text += units[i];
            continue;
        }
        if (minus) text += "⁻";
        for (; digit < units.size() && is_digit(units[digit]); ++digit) {
            text += kDigits[units[digit] - '0'];
        }
        i = digit - 1;
    }
    return text;
}

Formula axis_name(std::string_view text) {
    const std::string all = plain(text);
    const auto words = [](std::string_view some) {
        return Formula{.kind = FormulaKind::Function, .text = with_raised_digits(some)};
    };
    const std::optional<Cut> brackets = cut_brackets(all);
    const std::optional<Cut> slash = cut_slash(all);
    const auto with_note = [&](const std::optional<Cut>& cut) -> std::optional<Formula> {
        const auto quantity = cut ? mathematics(cut->quantity) : std::nullopt;
        if (!quantity) return std::nullopt;
        // v / (m/s) and v/(m/s) as they are typed, and v (m/s) also for v(m/s)
        const bool space = cut == brackets || all[cut->quantity.size()] == ' ';
        return row({*quantity, words((space ? " " : "") + std::string(cut->note))});
    };
    const bool unit = brackets && (brackets->note.front() == '[' || is_unit(brackets->inside));
    std::optional<Formula> set = with_note(unit ? brackets : slash);
    if (!set && !all.starts_with('(')) set = mathematics(all);  // f(x), 1/T
    if (!set) set = with_note(brackets);                        // v (car)
    return set.value_or(words(all));
}

bool is_unit(std::string_view text) {
    bool found = false;
    std::string word;
    const auto take_word = [&] {
        if (word.empty()) return true;
        found = true;
        const bool is_known = is_unit_word(word);
        word.clear();
        return is_known;
    };
    for (std::size_t i = 0; i < text.size();) {
        const expr::Utf8Char c = expr::decode_utf8(text, i);
        const std::string_view typed = text.substr(i, c.length);
        i += c.length;
        const bool letter = (c.code_point >= U'a' && c.code_point <= U'z') ||
                            (c.code_point >= U'A' && c.code_point <= U'Z') || typed == "µ" ||
                            typed == "μ" || typed == "Ω" || typed == "Ω";
        if (letter) {
            word += typed == "Ω" ? "Ω" : typed;  // the sign for ohm, which is not the letter
            continue;
        }
        if (!take_word()) return false;
        if (std::ranges::contains(kUnitSigns, typed)) {
            found = true;
            continue;
        }
        constexpr std::string_view kBetween[] = {" ", "/", "·", "⋅", "*", ".", "^", "-", "−", "(",
                                                 ")", "⁻", "⁰", "¹", "²", "³", "⁴", "⁵", "⁶", "×"};
        if (!is_digit(typed[0]) && !std::ranges::contains(kBetween, typed)) return false;
    }
    return take_word() && found;
}

Heading read_heading(std::string_view text, bool typed, const std::set<std::string>& others,
                     const Names& sheet) {
    const std::string heading = plain(text);
    if (heading.empty()) return {};
    const std::string_view all = heading;
    if (const std::size_t equals = equals_in(all); equals != std::string_view::npos) {
        const Heading left = read_heading(trimmed(all.substr(0, equals)), true, others, sheet);
        const std::string_view right = trimmed(all.substr(equals + 1));
        if (!left.name.empty() && left.formula.empty()) {
            if (typed) {
                return {.name = left.name, .note = std::string(trimmed(all.substr(equals)))};
            }
            Heading result = read_heading(right, false, others, sheet);
            if (result.formula
                    .empty()) {  // p = q is a copy of the column q, and p = is nothing yet
                result.formula = result.name.empty() ? std::string(right) : result.name;
                if (result.name.empty()) result.note.clear();
            }
            result.name = left.name;
            if (result.note.empty()) result.note = left.note;
            return result;
        }
        return {.note = heading};
    }

    Names names = sheet;
    names.imaginary = false;  // i is a current here, or the number of a row
    for (const std::string& name : others) names.variables.insert(name);
    const auto formula = [&](std::string_view quantity, std::string_view note) {
        return Heading{.formula = std::string(quantity), .note = std::string(note)};
    };
    const auto uses_column = [&others](const Known& known) {
        return std::ranges::any_of(known.uses.variables, [&others](const std::string& name) {
            return others.contains(name);
        });
    };

    const Known whole = known_in(all, names);
    if (is_column_name(all)) {
        // ab is a times b if both are known and one is a column, unless it is a name itself.
        const bool product = !typed && whole.all && uses_column(whole) &&
                             !names.variables.contains(name_of(all)) &&
                             !names.functions.contains(name_of(all));
        return product ? formula(all, "") : Heading{.name = name_of(all)};
    }

    // P(X = x) also if nothing says yet what X is. Above numbers it is P, with a note.
    if (!typed && whole.readable && !whole.uses.randoms.empty()) return formula(all, "");

    const std::optional<Cut> brackets = cut_brackets(all);
    const std::optional<Cut> slash = cut_slash(all);
    // v/v[1] and L[2] for a column v and a list L
    if (!typed && brackets && can_be_place(*brackets) && whole.readable && whole.all) {
        return formula(all, "");
    }
    for (const std::optional<Cut>& cut : {brackets, slash}) {
        if (!cut || !is_column_name(cut->quantity)) continue;
        const std::string name = name_of(cut->quantity);
        const Known inside = known_in(cut->inside, names);
        // f(h) for a function f and a column h, but t (s) also if there is a column s; and v/t for
        // the columns v and t, but t/s.
        const bool function = sheet.functions.contains(name) || (sheet.y && name == "y");
        const bool call = cut->note.front() == '(' && function && uses_column(inside);
        const bool quotient = cut->note.front() == '/' && names.variables.contains(name) &&
                              inside.all && uses_column(inside);
        if (!typed && (call || quotient)) break;
        if (cut->note.front() != '(' || is_unit(cut->inside) || typed) return named(*cut);
        if (!whole.all && !uses_column(inside) &&
            !std::ranges::contains(inside.uses.variables, "x"))
            return named(*cut);
    }

    // A formula with a unit after it, or one whose names all mean something. T^2 (s^2) has a unit
    // also if there is a column s, but u/v has none if there is a column v.
    const auto has_unit = [&](const std::optional<Cut>& cut) {
        if (!cut) return false;
        const Known quantity = known_in(cut->quantity, names);
        if (!quantity.readable || quantity.one_name || !quantity.has_names()) return false;
        const bool unit = cut->note.front() == '[' || is_unit(cut->inside);
        return unit && (quantity.all || ((has_operator(cut->quantity) || quantity.builtin) &&
                                         (quantity.any || quantity.only_short)));
    };
    if (has_unit(brackets)) return formula(brackets->quantity, brackets->note);
    // 2pi is the same in every row, but e or 2020 above a column is most likely what it is about.
    const bool label = typed || whole.one_name || whole.one_number;
    if (whole.readable && whole.all && (whole.has_names() || !label)) return formula(all, "");
    if (has_unit(slash)) return formula(slash->quantity, slash->note);
    // k x, if nothing says what k is, is a formula too; and so is 1/q, but not Distance-time.
    const bool mathematics = whole.readable && whole.has_names() && (whole.any || whole.only_short);
    const std::optional<Cut> words = cut_words(all);
    if (words && (typed || !mathematics || !whole.only_short ||
                  (!whole.any && !has_operator(words->note)))) {
        return named(*words);
    }
    const bool product = is_digit(all[0]) && whole.only_short;  // 2x
    if (mathematics && (has_operator(all) || whole.builtin || !whole.uses.functions.empty() ||
                        product || (words && whole.any))) {
        return formula(all, "");
    }
    return {.note = heading};
}

std::vector<ProperHeading> proper_headings(const std::vector<NewHeading>& headings,
                                           const Names& defined) {
    Names sheet = defined;
    sheet.columns.clear();  // those of other tables mean nothing here
    const std::size_t count = headings.size();
    std::vector<std::string> texts;
    std::vector<std::string> names;  // that are sure
    for (const NewHeading& heading : headings) {
        texts.push_back(heading.read ? heading.read->text : plain(heading.text));
        names.push_back(heading.read ? heading.read->heading.name
                                     : sure_name(texts.back(), heading.typed));
    }
    const auto read_beside = [&](std::size_t c) {
        if (headings[c].read) return headings[c].read->heading;
        std::set<std::string> others;
        for (std::size_t k = 0; k < count; ++k) {
            if (k != c && !names[k].empty() && names[k] != names[c]) others.insert(names[k]);
        }
        return read_heading(texts[c], headings[c].typed, others, sheet);
    };
    // Those above numbers first: then v - v(t) is a formula with the v of a column v(t). And then
    // the others twice, because one of them can have a name that was not sure.
    std::vector<Heading> read(count);
    for (const bool typed : {true, false, false}) {
        for (std::size_t c = 0; c < count; ++c) {
            if (headings[c].typed == typed) read[c] = read_beside(c);
        }
        for (std::size_t c = 0; c < count; ++c) {
            if (headings[c].typed != typed) continue;
            if (typed || !std::ranges::contains(names, read[c].name)) names[c] = read[c].name;
        }
    }

    std::set<std::string> taken;
    for (const Heading& heading : read) taken.insert(heading.name);
    // The first of base, base2, base3 … or of base1, base2 … that is free.
    const auto free_name = [&taken](const std::string& base, std::size_t from) {
        for (std::size_t k = from;; ++k) {
            const std::string name = k == 0 ? base : std::format("{}{}", base, k);
            if (taken.insert(name).second) return name;
            if (k == 0) ++k;  // y, then y2
        }
    };

    // The columns without a name or a formula.
    const auto nameless = [&read](std::size_t c) {
        return read[c].name.empty() && read[c].formula.empty();
    };
    std::size_t nameless_beside = 0;
    for (std::size_t c = 1; c < count; ++c) nameless_beside += nameless(c) ? 1U : 0U;
    for (std::size_t c = 0; c < count; ++c) {
        if (!nameless(c)) continue;
        const std::string name =
            c == 0 ? free_name("x", 0) : free_name("y", nameless_beside > 1 ? 1 : 0);
        texts[c] = texts[c].empty() ? name : name + " " + texts[c];
        read[c].name = name;
    }

    // Columns with the same name. Those that were there keep it.
    for (std::size_t c = 0; c < count; ++c) {
        const std::string name = read[c].name;
        if (name.empty()) continue;
        std::vector<std::size_t> same;
        for (std::size_t k = 0; k < count; ++k) {
            if (read[k].name == name) same.push_back(k);
        }
        if (same.size() < 2) continue;
        // One that the fits have read, or else one that was there, and first of all with numbers
        const auto rank = [&headings](std::size_t k) {
            return headings[k].read ? 0 : headings[k].is_new ? 3 : headings[k].typed ? 1 : 2;
        };
        const std::size_t old = *std::ranges::min_element(same, {}, rank);
        // T, T and T become T1, T2 and T3; but T1 and T1 become T1 and T2.
        const std::string base = name.substr(0, name.find_last_not_of("0123456789") + 1);
        const bool numbered = base != name;
        const std::size_t kept = rank(old) < 3 ? old : numbered ? same.front() : count;
        if (kept == count) taken.erase(name);
        for (const std::size_t k : same) {
            if (k == kept) continue;
            const std::string next = free_name(base, kept == count || numbered ? 1 : 2);
            const std::size_t end = texts[k].find_first_of(" (/[=");
            texts[k] = next + (end == std::string::npos ? "" : texts[k].substr(end));
            read[k].name = next;
        }
    }

    // Now that all of them have their names, v^2 can use a v that was not sure.
    for (std::size_t c = 0; c < count; ++c) names[c] = read[c].name;
    std::vector<ProperHeading> proper;
    for (std::size_t c = 0; c < count; ++c) proper.push_back({texts[c], read_beside(c)});
    return proper;
}

}  // namespace calc::sheet
