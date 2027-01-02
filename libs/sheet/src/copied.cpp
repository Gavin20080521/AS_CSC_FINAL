#include "calc/sheet/copied.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <format>
#include <limits>
#include <ranges>
#include <utility>

#include "calc/expr/display.hpp"

namespace calc::sheet {
namespace {

std::string with_commas(std::span<const std::string> texts) {
    std::string all;
    for (const std::string& text : texts) all += (all.empty() ? "" : ", ") + text;
    return all;
}

// ---- Rounding ----

bool is_digit(char c) { return c >= '0' && c <= '9'; }

// A decimal in a text: 2.25, or 1.5e-7
struct Decimal {
    std::size_t from = 0;
    std::size_t to = 0;
    std::string whole{};     // the digits before the point
    std::string fraction{};  // and behind it
    std::optional<int> exponent{};

    // How many 0 come first behind the point. None for 2.25 and 1.5e-7, where the first digit
    // counts.
    std::optional<std::size_t> zeros() const {
        if (exponent || whole != "0") return std::nullopt;
        return std::min(fraction.find_first_not_of('0'), fraction.size());
    }
};

// The number that begins with the digit at `i`; also one without decimals.
Decimal number_at(std::string_view text, std::size_t i) {
    const auto digits = [text](std::size_t from) {
        std::size_t to = from;
        while (to < text.size() && is_digit(text[to])) ++to;
        return std::string(text.substr(from, to - from));
    };
    Decimal number{.from = i, .whole = digits(i)};
    number.to = i + number.whole.size();
    if (number.to < text.size() && text[number.to] == '.') {
        number.fraction = digits(number.to + 1);
        number.to += 1 + number.fraction.size();
    }
    if (number.to < text.size() && text[number.to] == 'e') {  // not the e of 5e^(2i)
        const std::size_t sign = text.substr(number.to + 1).starts_with('-') ? 1 : 0;
        const std::string exponent = digits(number.to + 1 + sign);
        if (!exponent.empty() && exponent.size() < 5) {
            number.exponent = (sign == 1 ? -1 : 1) * std::atoi(exponent.c_str());
            number.to += 1 + sign + exponent.size();
        }
    }
    return number;
}

std::vector<Decimal> decimals_in(std::string_view text) {
    std::vector<Decimal> found;
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (!is_digit(text[i])) continue;
        // The 0 of v0 belongs to a name, also when that is Greek.
        const char before = i == 0 ? ' ' : text[i - 1];
        const bool in_name = (before >= 'a' && before <= 'z') || (before >= 'A' && before <= 'Z') ||
                             before == '_' || (static_cast<unsigned char>(before) & 0x80U) != 0;
        const Decimal number = number_at(text, i);
        i = number.to - 1;
        if (!in_name && (!number.fraction.empty() || number.exponent)) found.push_back(number);
    }
    return found;
}

std::string raised(int exponent) {
    static constexpr std::string_view kRaised[] = {"⁰", "¹", "²", "³", "⁴",
                                                   "⁵", "⁶", "⁷", "⁸", "⁹"};
    std::string text = exponent < 0 ? "⁻" : "";
    for (const char digit : std::to_string(std::abs(exponent))) text += kRaised[digit - '0'];
    return text;
}

// The number with `places` digits behind its point. A 5 is rounded up, as in school: the digits are
// those that the user sees, so 0.125 becomes 0.13. 1.5e-7 is 1.5 × 10⁻⁷ for a reader, but not for a
// spreadsheet.
std::string rounded(const Decimal& number, std::size_t places, bool for_reader = true) {
    std::string digits = number.whole + number.fraction;
    std::size_t whole = number.whole.size();
    const std::size_t count = whole + places;
    const bool up = count < digits.size() && digits[count] >= '5';
    digits.resize(count, '0');
    if (up) {
        std::size_t k = count;
        while (k > 0 && digits[k - 1] == '9') digits[--k] = '0';
        if (k > 0) {
            ++digits[k - 1];
        } else {
            digits.insert(digits.begin(), '1');
            ++whole;
        }
    }
    int exponent = number.exponent.value_or(0);
    if (number.exponent && whole > 1) {  // 9.99e5 is 1.0e6
        digits.pop_back();
        whole = 1;
        ++exponent;
    }
    std::string text = digits.substr(0, whole);
    if (places > 0) text += "." + digits.substr(whole, places);
    if (!number.exponent) return text;
    return for_reader ? text + " × 10" + raised(exponent) : std::format("{}e{}", text, exponent);
}

bool is_zero(std::string_view text) {
    return text.find_first_not_of("0.") == std::string_view::npos;
}

// ---- The line with its result ----

// Whether the first number of a result is the value, and not only its first ten digits.
bool is_equal(const std::string& first, double value) {
    char* end = nullptr;
    const double shown = std::strtod(first.c_str(), &end);
    const bool is_decimal = end != first.c_str() && *end == '\0';
    return !is_decimal || std::fabs(shown - value) <= 1e-14 * std::fabs(value);
}
bool is_shown_exactly(double value) { return is_equal(expr::format_for_display(value), value); }

bool is_equal(const Line& line) {
    if (line.copies.empty()) return true;
    if (line.value) return is_equal(line.copies.front(), *line.value);
    if (line.complex && line.copies.size() == 1) {
        return is_shown_exactly(line.complex->re) && is_shown_exactly(line.complex->im);
    }
    return true;  // f'(x) = 2x
}

// A result can begin with its ≈ itself: a list of decimals does.
bool has_sign(const Formula& result) {
    return result.kind == FormulaKind::Row && !result.parts.empty() &&
           result.parts.front().kind == FormulaKind::Operator;
}
void add_result(std::vector<Formula>& parts, const Formula& result, bool equal) {
    if (!has_sign(result)) parts.push_back(sign(equal ? "=" : "≈"));
    parts.push_back(result);
}

// R² = 0.9995, or R² > 0.9999999999
Formula r_squared(const std::string& text) {
    const bool has_sign = text.starts_with('>');
    return row({{.kind = FormulaKind::Power,
                 .parts = {{.kind = FormulaKind::Name, .text = "R"},
                           {.kind = FormulaKind::Number, .text = "2"}}},
                sign(has_sign ? ">" : "="),
                {.kind = FormulaKind::Number, .text = has_sign ? text.substr(2) : text}});
}

Formula lines_of(std::vector<Formula> lines) {
    if (lines.size() == 1) return std::move(lines.front());
    return {.kind = FormulaKind::Lines, .parts = std::move(lines)};
}

}  // namespace

std::vector<std::string> rounded_texts(std::string_view text) {
    const std::vector<Decimal> numbers = decimals_in(text);
    if (numbers.empty()) return {};
    // The largest number decides where the places begin.
    std::size_t zeros = std::numeric_limits<std::size_t>::max();
    bool below_1 = true;
    for (const Decimal& number : numbers) {
        const std::optional<std::size_t> own = number.zeros();
        if (own) {
            zeros = std::min(zeros, *own);
        } else if (!number.exponent) {
            below_1 = false;
        }
    }
    const std::size_t first =
        below_1 && zeros != std::numeric_limits<std::size_t>::max() ? zeros + 1 : 0;
    std::vector<std::string> all;
    for (std::size_t k = 0; k < 5; ++k) {
        std::string result;
        std::size_t at = 0;
        for (const Decimal& number : numbers) {
            const std::string digits = rounded(number, number.exponent ? k : first + k);
            result += text.substr(at, number.from - at);
            // −0.04 becomes 0.0. In 3 - 0.04 there is a space behind the minus, so it stays.
            const bool is_negative = result.ends_with('-') &&
                                     (result.size() == 1 ||
                                      std::string_view("([, ").contains(result[result.size() - 2]));
            if (is_negative && is_zero(digits)) result.pop_back();
            result += digits;
            at = number.to;
        }
        all.push_back(result + std::string(text.substr(at)));
    }
    return all;
}

std::vector<std::string> rounded_cells(std::span<const std::string> cells, std::size_t places) {
    const auto number_of = [](std::string_view cell) -> std::optional<Decimal> {
        const std::size_t sign = cell.starts_with('-') ? 1 : 0;
        if (sign == cell.size() || !is_digit(cell[sign])) return std::nullopt;
        const Decimal number = number_at(cell, sign);
        return number.to == cell.size() ? std::optional(number) : std::nullopt;
    };
    std::size_t most = 0;
    for (const std::string& cell : cells) {
        const std::optional<Decimal> number = number_of(cell);
        if (number && !number->exponent) most = std::max(most, number->fraction.size());
    }
    std::vector<std::string> all;
    for (const std::string& cell : cells) {
        const std::optional<Decimal> number = number_of(cell);
        if (!number) {
            all.push_back(cell);  // a word, or nothing
            continue;
        }
        const std::size_t longest = number->exponent ? number->fraction.size() : most;
        const std::string digits = rounded(*number, std::min(places, longest), false);
        all.push_back((number->from > 0 && !is_zero(digits) ? "-" : "") + digits);
    }
    return all;
}

std::vector<std::string> copied_texts(const ShownValue& row) {
    const std::span<const std::string> copies = row.copies;
    if (copies.empty()) return {};
    const std::size_t count = std::clamp<std::size_t>(row.numbers, 1, copies.size());
    std::vector<std::string> texts{with_commas(copies.last(count))};
    for (std::size_t k = 0; k + count < copies.size(); k += count) {
        texts.push_back(with_commas(copies.subspan(k, count)));
    }
    return texts;
}

std::vector<std::string> copied_texts(const Line& line) {
    if (line.fit && !line.fit->copied.empty()) return {line.fit->copied};
    const bool has_rows =
        line.kind != LineKind::List && line.kind != LineKind::Statistics &&
        std::ranges::any_of(line.rows, [](const ShownValue& row) { return !row.copies.empty(); });
    if (has_rows) {
        // All solutions together. They need their names if there are two: x = 2, y = 1.
        std::vector<std::vector<std::string>> rows;
        std::vector<std::string> names;
        bool same_name = true;
        bool has_exact = false;
        for (const ShownValue& row : line.rows) {
            if (row.copies.empty()) continue;  // "No real solution", "k ∈ ℤ"
            same_name = same_name && (names.empty() || names.front() == row.name);
            names.push_back(row.name);
            rows.push_back(copied_texts(row));
            has_exact = has_exact || rows.back().size() > 1;
        }
        const auto together = [&](bool exact) {
            std::vector<std::string> numbers;
            for (std::size_t k = 0; k < rows.size(); ++k) {
                std::string number = rows[k][exact && rows[k].size() > 1 ? 1 : 0];
                const std::string name = names[k] + " = ";
                if (!same_name && !names[k].empty() && !number.starts_with(name)) {
                    number.insert(0, name);
                }
                numbers.push_back(std::move(number));
            }
            return with_commas(numbers);
        };
        std::vector<std::string> texts{together(false)};
        if (has_exact) texts.push_back(together(true));
        return texts;
    }
    std::vector<std::string> texts(line.copies.rbegin(), line.copies.rend());
    // A matrix of fractions does not show its decimals.
    if (line.kind == LineKind::Matrix && texts.size() == 2 && line.result_text != texts[0] &&
        !line.result_text.starts_with("≈")) {
        std::swap(texts[0], texts[1]);
    }
    return texts;
}

std::optional<Formula> whole_line(const Line& line, const TypedRow& typed) {
    if (line.fit && line.fit->column && !line.fit->copied.empty()) {
        std::vector<Formula> lines{line.fit->label};
        if (const std::string& text = line.fit->r_squared_text; !text.empty()) {
            lines.push_back(r_squared(text));
        }
        return lines_of(std::move(lines));
    }
    std::optional<Formula> seen = formula_of(typed);
    if (!seen || line.kind == LineKind::Empty) return std::nullopt;
    std::vector<Formula> parts{std::move(*seen)};
    switch (line.kind) {
        case LineKind::Equation:
        case LineKind::Fit: {
            // Whether 2^10 = 1024 is true, a reader sees.
            if (line.kind == LineKind::Equation && line.unknown.empty() && line.joined == 0) break;
            const std::size_t single = line.rows.size() - std::min(line.joined, line.rows.size());
            for (const ShownValue& one : line.rows | std::views::take(single)) {
                parts.push_back(one.formula);
            }
            if (line.joined > 0) {
                Formula solution{.kind = FormulaKind::System};
                for (const ShownValue& one : line.rows | std::views::drop(single)) {
                    solution.parts.push_back(one.formula);
                }
                parts.push_back(std::move(solution));
            }
            return lines_of(std::move(parts));
        }
        case LineKind::Points: {
            if (line.rows.empty()) break;
            const bool equal =
                std::ranges::all_of(line.rows,
                                    [](const ShownValue& one) { return one.copies.size() > 1; }) ||
                std::ranges::all_of(line.points, [](const Point& point) {
                    return is_shown_exactly(point.x) && is_shown_exactly(point.y);
                });
            for (std::size_t k = 0; k < line.rows.size(); ++k) {
                if (k == 0) {
                    add_result(parts, line.rows[k].formula, equal);
                } else {
                    parts.push_back({.kind = FormulaKind::Number, .text = ", "});
                    parts.push_back(line.rows[k].formula);
                }
            }
            break;
        }
        case LineKind::List:
            for (const ShownValue& one : line.rows) add_result(parts, one.formula, true);
            break;
        default:
            // The result of 3 + 4i is 3 + 4i.
            if (line.result && latex(*line.result) != latex(parts.front())) {
                add_result(parts, *line.result, is_equal(line));
            }
    }
    return row(std::move(parts));
}

}  // namespace calc::sheet
