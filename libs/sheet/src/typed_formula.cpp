// A line as it is typed and seen (typed.hpp) as a formula, for other programs (step 24).
#include <algorithm>
#include <cstddef>
#include <iterator>
#include <optional>
#include <span>
#include <utility>
#include <vector>

#include "calc/sheet/formula.hpp"
#include "calc/sheet/typed.hpp"

namespace calc::sheet {
namespace {

using Items = std::span<const TypedItem>;

Formula text(FormulaKind kind, std::string_view characters) {
    return {.kind = kind, .text = std::string(characters)};
}
Formula number(std::string_view characters) { return text(FormulaKind::Number, characters); }
Formula group(FormulaKind kind, std::vector<Formula> parts) {
    return {.kind = kind, .parts = std::move(parts)};
}

bool is_sign(TypedKind kind) {
    switch (kind) {
        case TypedKind::Operator:
        case TypedKind::Relation:
        case TypedKind::Comma:
        case TypedKind::NextRow:
        case TypedKind::Sign:
        case TypedKind::Dots:
            return true;
        default:
            return false;
    }
}

// Whether the app shows a space before items[i], so that 2 sin x is not 2sinx.
bool has_space_before(Items items, std::size_t i) {
    if (i == 0 || items[i].joined) return false;
    const TypedKind kind = items[i].kind;
    const TypedKind previous = items[i - 1].kind;
    if (is_sign(previous)) return false;
    switch (kind) {
        case TypedKind::Parentheses:
        case TypedKind::Brackets:
        case TypedKind::Bars:
            return previous == TypedKind::Integral || previous == TypedKind::Matrix;
        case TypedKind::Matrix:
        case TypedKind::Integral:
            return true;
        case TypedKind::Word:
        case TypedKind::Upright:
            return true;
        case TypedKind::Letter:
        case TypedKind::Digit:
        case TypedKind::Sign:
        case TypedKind::Fraction:
        case TypedKind::Root:
        case TypedKind::Choice:
            if (previous == TypedKind::Power) {  // sin² x
                return i > 1 && items[i - 2].kind == TypedKind::Upright;
            }
            return previous == TypedKind::Word || previous == TypedKind::Upright ||
                   previous == TypedKind::Mark || previous == TypedKind::Matrix ||
                   previous == TypedKind::Integral;
        default:
            return false;
    }
}

// Makes formulas of rows, until it finds something that is not finished, or that means nothing.
class Converter {
  public:
    bool failed() const { return failed_; }

    Formula line(const TypedRow& line) {
        std::vector<Formula> equations;
        std::size_t from = 0;
        for (std::size_t i = 0; i <= line.items.size(); ++i) {
            if (i < line.items.size() && line.items[i].kind != TypedKind::NextRow) continue;
            const Items equation = Items(line.items).subspan(from, i - from);
            if (equation.empty()) failed_ = true;
            equations.push_back(row_of(equation, line.after_result && from == 0));
            from = i + 1;
        }
        if (equations.size() == 1) return std::move(equations.front());
        return group(FormulaKind::System, std::move(equations));
    }

  private:
    Formula part(const TypedRow& typed) {
        if (typed.items.empty() && !typed.after_result) failed_ = true;
        return row_of(typed.items, typed.after_result);
    }

    Formula row_of(Items items, bool after_result = false) {
        std::vector<Formula> parts;
        if (after_result) {
            parts.push_back(text(FormulaKind::Function, "Ans"));  // · 2, ^2
        }
        for (std::size_t i = 0; i < items.size();) {
            if (has_space_before(items, i)) parts.push_back(text(FormulaKind::Space, ""));
            i += add_item(items, i, parts);
        }
        return row(std::move(parts));
    }

    // The letters or digits of one name or number, and how many items they are.
    static std::pair<std::string, std::size_t> together(Items items, std::size_t i) {
        std::string all = items[i].text;
        std::size_t k = i + 1;
        for (; k < items.size() && items[k].joined && items[k].kind == items[i].kind; ++k) {
            all += items[k].text;
        }
        return {all, k - i};
    }

    // Puts items[i], and those that are one name or number with it, behind `parts`. Returns how
    // many items that were.
    std::size_t add_item(Items items, std::size_t i, std::vector<Formula>& parts) {
        const TypedItem& item = items[i];
        const auto rows = [this, &item] {
            std::vector<Formula> all;
            for (const TypedRow& one : item.rows) all.push_back(part(one));
            return all;
        };
        const auto with_commas = [this, &item] {
            std::vector<Formula> all;
            for (const TypedRow& one : item.rows) {
                if (!all.empty()) all.push_back(number(", "));
                all.push_back(part(one));
            }
            return row(std::move(all));
        };
        switch (item.kind) {
            case TypedKind::Digit: {
                const auto [digits, count] = together(items, i);
                parts.push_back(digits_formula(digits));
                return count;
            }
            case TypedKind::Letter:
                parts.push_back(item.text == "π" ? number("π")
                                                 : text(FormulaKind::Name, item.text));
                return 1;
            case TypedKind::Word: {
                const auto [name, count] = together(items, i);
                parts.push_back(text(FormulaKind::Name, name));
                return count;
            }
            case TypedKind::Upright: {
                const auto [name, count] = together(items, i);
                parts.push_back(text(FormulaKind::Function, name));
                return count;
            }
            case TypedKind::Lowered: {
                const auto [lowered, count] = together(items, i);
                const bool digits = lowered.find_first_not_of("0123456789") == std::string::npos;
                wrap_last(parts, FormulaKind::Subscript,
                          text(digits ? FormulaKind::Number : FormulaKind::Name, lowered));
                return count;
            }
            case TypedKind::Differential:
                parts.push_back(text(FormulaKind::Space, ""));
                parts.push_back(text(FormulaKind::Name, item.text));
                return 1;
            case TypedKind::Operator:
            case TypedKind::Relation:
                parts.push_back(sign(item.text));
                return 1;
            case TypedKind::Comma:
                parts.push_back(number(", "));
                return 1;
            case TypedKind::Sign:
            case TypedKind::Dots:
            case TypedKind::Mark:
                parts.push_back(number(item.text));
                return 1;
            case TypedKind::NextRow:  // only between the equations of a system: see line()
            case TypedKind::Caret:
                return 1;
            case TypedKind::Wrong:
                failed_ = true;
                return 1;
            case TypedKind::Fraction:
                parts.push_back(group(FormulaKind::Fraction, rows()));
                return 1;
            case TypedKind::Power:
                wrap_last(parts, FormulaKind::Power, part(item.rows[0]));
                return 1;
            case TypedKind::Root: {
                std::vector<Formula> inside = rows();
                if (!item.text.empty()) inside.push_back(number(item.text));
                parts.push_back(group(FormulaKind::Root, std::move(inside)));
                return 1;
            }
            case TypedKind::Choice:
                parts.push_back({.kind = FormulaKind::Choice, .text = item.text, .parts = rows()});
                return 1;
            case TypedKind::Parentheses: {
                Formula inside = with_commas();
                // (10 nCr 3) has one pair of parentheses, not two.
                const bool has_its_own = inside.kind == FormulaKind::Choice && inside.text == "C";
                parts.push_back(has_its_own ? std::move(inside) : parentheses(std::move(inside)));
                return 1;
            }
            case TypedKind::Brackets:
                parts.push_back(brackets(with_commas()));
                return 1;
            case TypedKind::Matrix:
                parts.push_back({.kind = FormulaKind::Matrix, .text = item.text, .parts = rows()});
                return 1;
            case TypedKind::Bars:
                parts.push_back(group(FormulaKind::Absolute, rows()));
                return 1;
            case TypedKind::Integral:
                parts.push_back(integral(item));
                return 1;
        }
        return 1;  // not reached
    }

    // With the last of `parts` as its first one: x in x^2. Of 30°² it is the 30 with its °.
    void wrap_last(std::vector<Formula>& parts, FormulaKind kind, Formula second) {
        const auto is_mark = [](const Formula& formula) {
            return formula.kind == FormulaKind::Number &&
                   (formula.text == "°" || formula.text == "!" || formula.text == "′");
        };
        auto first = parts.end();
        while (first != parts.begin() && is_mark(*std::prev(first))) --first;
        if (first == parts.begin()) {
            failed_ = true;
            return;
        }
        --first;
        std::vector<Formula> base(std::make_move_iterator(first),
                                  std::make_move_iterator(parts.end()));
        parts.erase(first, parts.end());
        parts.push_back(group(kind, {row(std::move(base)), std::move(second)}));
    }

    Formula integral(const TypedItem& item) {
        const Items inside = item.rows[2].items;
        Items integrated = inside;
        Formula name = text(FormulaKind::Name, item.text);
        if (item.text.empty()) {  // its dx is typed
            const auto d = std::ranges::find(inside, TypedKind::Differential, &TypedItem::kind);
            const auto at = static_cast<std::size_t>(d - inside.begin());
            integrated = inside.first(at);
            const Items variable = d == inside.end() ? Items() : inside.subspan(at + 1);
            if (variable.empty()) failed_ = true;
            name = row_of(variable);
        }
        if (integrated.empty()) failed_ = true;
        Formula inside_formula = row_of(integrated);
        // The app shows where the integral ends. In a textbook, the sum x² − x has parentheses.
        const bool is_sum = std::ranges::any_of(
            integrated.subspan(integrated.empty() ? 0 : 1), [](const TypedItem& one) {
                return one.kind == TypedKind::Operator && (one.text == "+" || one.text == "−");
            });
        if (is_sum) inside_formula = parentheses(std::move(inside_formula));
        return group(FormulaKind::Integral, {part(item.rows[0]), part(item.rows[1]),
                                             std::move(inside_formula), std::move(name)});
    }

    bool failed_ = false;
};

}  // namespace

std::optional<Formula> formula_of(const TypedRow& line) {
    Converter converter;
    Formula formula = converter.line(line);
    if (converter.failed()) return std::nullopt;
    return formula;
}

}  // namespace calc::sheet
