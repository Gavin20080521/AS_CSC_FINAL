#include "calc/sheet/exact.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <format>
#include <iterator>
#include <numbers>
#include <numeric>
#include <string_view>
#include <utility>
#include <vector>

#include "calc/expr/display.hpp"
#include "calc/expr/fraction.hpp"
#include "calc/graph/x_values.hpp"

namespace calc::sheet {
namespace {

using Form = ExactNumber::Form;

constexpr double kTolerance = expr::kFractionTolerance;  // 10^-14, as for >Frac

// m = outside² · inside, where inside has no square factor and is at most kMaxRoot; nothing if
// m has no such inside. m is at least 1. The first inside that leaves a square has no square
// factor: if 12 = 4 · 3 did, 3 would have, before it. At most 1000 tries, however large m is.
std::optional<std::pair<std::int64_t, std::int64_t>> split_square(std::int64_t m) {
    for (std::int64_t inside = 1; inside <= kMaxRoot && inside <= m; ++inside) {
        if (m % inside != 0) continue;
        const std::int64_t rest = m / inside;
        const std::int64_t outside = std::llround(std::sqrt(static_cast<double>(rest)));
        if (outside * outside == rest) return std::pair{outside, inside};
    }
    return std::nullopt;
}

// ±(whole/below)·√root, found from the square of the value: 18 for 3√2, 3/4 for √3/2.
std::optional<ExactNumber> find_root(double value) {
    const std::optional<expr::Fraction> square = expr::find_fraction(value * value);
    if (!square || square->numerator == 0) return std::nullopt;
    // |value| = √(n/d) = √(n·d)/d. n has at most 6 digits and d 4, so n·d cannot overflow.
    const auto split = split_square(square->numerator * square->denominator);
    if (!split || split->second == 1) return std::nullopt;  // 1: a fraction, found before
    const auto [outside, inside] = *split;
    const std::int64_t divisor = std::gcd(outside, square->denominator);
    return ExactNumber{.form = Form::Root,
                       .whole = (value < 0 ? -1 : 1) * (outside / divisor),
                       .below = square->denominator / divisor,
                       .root = inside};
}

// (whole + times·√root)/below: a root of A x² + B x + C = 0. For each A and B, the C that is
// nearest is tried. A root alone (B = 0) was looked for before, as were fractions.
std::optional<ExactNumber> find_root_sum(double value) {
    // No root is larger, with A, B and C up to kMaxQuadratic. And the square of a number near
    // 10^308 is infinite.
    if (std::fabs(value) > static_cast<double>(kMaxQuadratic + 1)) return std::nullopt;
    const double square = value * value;
    for (std::int64_t a = 1; a <= kMaxQuadratic; ++a) {
        for (std::int64_t b = -kMaxQuadratic; b <= kMaxQuadratic; ++b) {
            if (b == 0) continue;
            const double sum = static_cast<double>(a) * square + static_cast<double>(b) * value;
            const double nearest = -std::round(sum);
            if (std::fabs(nearest) > static_cast<double>(kMaxQuadratic)) continue;
            const double scale = std::fabs(static_cast<double>(a) * square) +
                                 std::fabs(static_cast<double>(b) * value) + std::fabs(nearest);
            if (std::fabs(sum + nearest) > 2 * kTolerance * scale) continue;
            const auto c = static_cast<std::int64_t>(nearest);
            if (std::gcd(std::gcd(a, b), c) != 1) continue;  // 2x² − 4 is x² − 2 again
            const std::int64_t discriminant = b * b - 4 * a * c;
            if (discriminant <= 0) continue;
            const auto split = split_square(discriminant);
            if (!split || split->second == 1) continue;  // 1: a fraction
            const auto [outside, inside] = *split;
            // value = (−b ± outside·√inside) / 2a: + for the larger of the two roots
            const bool larger = value > -static_cast<double>(b) / (2.0 * static_cast<double>(a));
            const std::int64_t whole = -b;
            const std::int64_t times = larger ? outside : -outside;
            const std::int64_t below = 2 * a;
            const std::int64_t divisor = std::gcd(std::gcd(whole, times), below);
            return ExactNumber{.form = Form::RootSum,
                               .whole = whole / divisor,
                               .below = below / divisor,
                               .root = inside,
                               .times = times / divisor};
        }
    }
    return std::nullopt;
}

// ---- Formulas ----

Formula whole_number(std::int64_t n) {  // n is at least 0
    return {.kind = FormulaKind::Number, .text = std::to_string(n)};
}
Formula minus() { return {.kind = FormulaKind::Number, .text = "−"}; }
Formula pi() { return {.kind = FormulaKind::Number, .text = "π"}; }
Formula root_of(std::int64_t radicand) {
    return {.kind = FormulaKind::Root, .parts = {whole_number(radicand)}};
}
Formula fraction(Formula above, Formula below) {
    return {.kind = FormulaKind::Fraction, .parts = {std::move(above), std::move(below)}};
}
// k·symbol, as in 3√2 and 2π; the symbol alone for k = 1.
Formula times_symbol(std::int64_t k, Formula symbol) {
    return k == 1 ? symbol : row({whole_number(k), std::move(symbol)});
}

// A formula as it is compared: rows inside rows are one row, thin spaces are left out, and the
// minus of −9 over 4 is in front of the fraction, as in −(9/4). So 3 sqrt(2), whose formula has
// a thin space, is the same as 3√2.
Formula normalized(const Formula& formula) {
    if (formula.kind == FormulaKind::Row) {
        std::vector<Formula> parts;
        for (const Formula& part : formula.parts) {
            Formula inner = normalized(part);
            if (inner.kind == FormulaKind::Space) continue;
            if (inner.kind == FormulaKind::Row) {
                for (Formula& piece : inner.parts) parts.push_back(std::move(piece));
            } else {
                parts.push_back(std::move(inner));
            }
        }
        if (parts.size() == 1) return std::move(parts.front());
        return {.kind = FormulaKind::Row, .parts = std::move(parts)};
    }
    Formula result{.kind = formula.kind, .text = formula.text};
    for (const Formula& part : formula.parts) result.parts.push_back(normalized(part));
    if (result.kind == FormulaKind::Fraction && result.parts[0].kind == FormulaKind::Row &&
        result.parts[0].parts.size() >= 2 && result.parts[0].parts[0] == minus()) {
        Formula& above = result.parts[0];
        above.parts.erase(above.parts.begin());
        if (above.parts.size() == 1) above = Formula(above.parts.front());
        return {.kind = FormulaKind::Row, .parts = {minus(), std::move(result)}};
    }
    return result;
}

bool same_formula(const Formula& a, const Formula& b) { return normalized(a) == normalized(b); }

std::int64_t power_of_ten(int exponent) {
    std::int64_t power = 1;
    for (int i = 0; i < exponent; ++i) power *= 10;
    return power;
}

// The digits after the point of a fraction as a decimal, if it ends: 2 for 9/4. Nothing for 1/3.
std::optional<int> decimals_of(const ExactNumber& number) {
    if (number.form != Form::Fraction) return std::nullopt;
    std::int64_t rest = number.below;
    int twos = 0;
    int fives = 0;
    while (rest % 2 == 0) {
        rest /= 2;
        ++twos;
    }
    while (rest % 5 == 0) {
        rest /= 5;
        ++fives;
    }
    if (rest != 1) return std::nullopt;
    return std::max(twos, fives);
}

// The significant digits of a fraction as a decimal, if it ends: 3 for 9/4 (2.25), 5 for 1/128
// (0.0078125). Nothing if it does not end, or if it has more than 12 digits after the point.
std::optional<int> digits_of(const ExactNumber& number) {
    const std::optional<int> decimals = decimals_of(number);
    if (!decimals || *decimals > 12) return std::nullopt;
    // The decimal without its point. At most 6 digits times 10^12 fits into 64 bits.
    std::int64_t all = std::llabs(number.whole) * (power_of_ten(*decimals) / number.below);
    if (all == 0) return 1;
    while (all % 10 == 0) all /= 10;
    int count = 0;
    for (; all > 0; all /= 10) ++count;
    return count;
}

// How a number is written as text: for people, as "(1 + √5)/2", or to be typed, as
// "(1+sqrt(5))/2".
struct Spelling {
    std::string_view minus;          // in front: "-" or "−"
    std::string_view plus;           // between: " + " or "+"
    std::string_view minus_between;  // " − ", " - " or "-"
    std::string_view pi;             // "π" or "pi"
    bool typed = false;              // sqrt(5) instead of √5
};

std::string spelled(const ExactNumber& number, const Spelling& spelling) {
    const auto times = [](std::int64_t k, std::string_view symbol) {
        return (k == 1 ? std::string() : std::to_string(k)) + std::string(symbol);
    };
    const std::string radicand = std::to_string(number.root);
    const std::string root = spelling.typed ? "sqrt(" + radicand + ")" : "√" + radicand;
    const std::string sign = number.whole < 0 ? std::string(spelling.minus) : "";
    const std::int64_t whole = std::llabs(number.whole);
    const std::string below = number.below == 1 ? "" : "/" + std::to_string(number.below);
    switch (number.form) {
        case Form::Fraction:
            return sign + std::to_string(whole) + below;
        case Form::Root:
            return sign + times(whole, root) + below;
        case Form::Pi:
            return sign + times(whole, spelling.pi) + below;
        case Form::RootSum: {
            const std::string sum =
                sign + std::to_string(whole) +
                std::string(number.times < 0 ? spelling.minus_between : spelling.plus) +
                times(std::llabs(number.times), root);
            return number.below == 1 ? sum : "(" + sum + ")" + below;
        }
    }
    return {};  // not reached
}

}  // namespace

std::optional<ExactNumber> find_exact(double value) {
    // Not a number, infinite, or so small that a double has fewer digits for it
    if (value != 0 && !std::isnormal(value)) return std::nullopt;
    if (const std::optional<expr::Fraction> fraction = expr::find_fraction(value)) {
        return ExactNumber{.whole = fraction->numerator, .below = fraction->denominator};
    }
    if (const std::optional<expr::Fraction> times = expr::find_fraction(value / std::numbers::pi)) {
        return ExactNumber{
            .form = Form::Pi, .whole = times->numerator, .below = times->denominator};
    }
    if (std::optional<ExactNumber> root = find_root(value)) return root;
    return find_root_sum(value);
}

Formula exact_formula(const ExactNumber& number) {
    const std::int64_t whole = std::llabs(number.whole);
    switch (number.form) {
        case Form::Fraction:
        case Form::Root:
        case Form::Pi: {
            Formula above = number.form == Form::Fraction ? whole_number(whole)
                            : number.form == Form::Root ? times_symbol(whole, root_of(number.root))
                                                        : times_symbol(whole, pi());
            Formula magnitude = number.below == 1
                                    ? std::move(above)
                                    : fraction(std::move(above), whole_number(number.below));
            return number.whole < 0 ? row({minus(), std::move(magnitude)}) : magnitude;
        }
        case Form::RootSum: {
            std::vector<Formula> parts;
            if (number.whole < 0) parts.push_back(minus());
            parts.push_back(whole_number(whole));
            parts.push_back(sign(number.times < 0 ? "−" : "+"));
            parts.push_back(times_symbol(std::llabs(number.times), root_of(number.root)));
            Formula sum = row(std::move(parts));
            if (number.below == 1) return sum;
            return fraction(std::move(sum), whole_number(number.below));
        }
    }
    return {};  // not reached
}

std::string exact_text(const ExactNumber& number, bool real_minus) {
    return spelled(number, {.minus = real_minus ? "−" : "-",
                            .plus = " + ",
                            .minus_between = real_minus ? " − " : " - ",
                            .pi = "π",
                            .typed = false});
}

std::string exact_input(const ExactNumber& number) {
    return spelled(number,
                   {.minus = "-", .plus = "+", .minus_between = "-", .pi = "pi", .typed = true});
}

std::string step_text(double from, double step, double k, bool decimal) {
    const double value = graph::x_value(from, step, k);
    if (!decimal) {
        if (const std::optional<ExactNumber> exact = find_exact(value)) return exact_input(*exact);
    }
    // Steps of a decimal give the double nearest to a decimal: all its digits. Others are cut off
    // where a result is.
    std::string text = std::format("{:.15g}", value);
    if (std::stod(text) != value) text = std::format("{:.10g}", value);
    return text == "-0" ? "0" : text;
}

bool shows_exactly(const ExactNumber& number) {
    const std::optional<int> digits = digits_of(number);
    return digits && *digits <= 10;
}

ShownValue shown_value(double value, bool decimal, const Formula* typed,
                       const std::optional<ExactNumber>& known) {
    const std::string decimal_text = expr::format_for_display(value);
    ShownValue plain{number_formula(value), decimal_text, {decimal_text}};
    if (decimal) return plain;
    const std::optional<ExactNumber> exact = known ? known : find_exact(value);
    if (!exact || (exact->form == Form::Fraction && exact->below == 1)) return plain;
    Formula formula = exact_formula(*exact);
    if (typed != nullptr && same_formula(formula, *typed)) return plain;
    const bool equal = shows_exactly(*exact);
    const std::string text = exact_text(*exact);
    return {row({std::move(formula), sign(equal ? "=" : "≈"), std::move(plain.formula)}),
            text + (equal ? " = " : " ≈ ") + decimal_text,
            {text, decimal_text}};
}

ShownValue with_name(std::string_view name, ShownValue value) {
    value.formula = row({name_formula(name), sign("="), std::move(value.formula)});
    value.text = std::format("{} = {}", name, value.text);
    value.name = name;
    return value;
}

ShownValue shown_words(std::string words) {
    return {.formula = {.kind = FormulaKind::Text, .text = words},
            .text = std::move(words),
            .copies = {}};
}

namespace {

// Whether an i can stand right behind it: 2.5i, but √3 i and 1/3 i
bool has_only_digits(std::string_view number) {
    return number.find_first_not_of("0123456789.") == std::string_view::npos;
}

// A formula, and the same as text
struct Written {
    Formula formula{};
    std::string text{};
};
Written operator+(const Written& a, const Written& b) {
    return {row({a.formula, b.formula}), a.text + b.text};
}
const Written kMinus{minus(), "-"};
const Written kThinSpace{{.kind = FormulaKind::Space}, " "};

bool is_whole(const ExactNumber& number) {
    return number.form == Form::Fraction && number.below == 1;
}

// A positive number: exactly if `exact` is one.
Written written(double value, const std::optional<ExactNumber>& exact) {
    if (exact) return {exact_formula(*exact), exact_text(*exact)};
    return {number_formula(value), expr::format_for_display(value)};
}

// 3 in front of e or i: nothing for 1, and (1 + √5) with parentheses.
Written as_factor(double value, const std::optional<ExactNumber>& exact) {
    Written number = written(value, exact);
    if (number.text == "1") return {};
    if (exact && exact->form == Form::RootSum && exact->below == 1) {
        number = {parentheses(std::move(number.formula)), "(" + number.text + ")"};
    }
    return has_only_digits(number.text) ? number : number + kThinSpace;
}

// Its value without its sign. Only the sign of 1 − √5 stays, because √5 − 1 has two too.
std::optional<ExactNumber> without_sign(std::optional<ExactNumber> number) {
    if (number && number->form != Form::RootSum) number->whole = std::llabs(number->whole);
    return number;
}
bool has_sign(double value, const std::optional<ExactNumber>& exact) {
    return value < 0 && !(exact && exact->form == Form::RootSum);
}

// "−1 + 2i", "√3 i", "−1 ± 2i"
Written written(const ComplexParts& number, const std::optional<ExactNumber>& re,
                const std::optional<ExactNumber>& im) {
    const auto [x, y] = number.value;
    Written all;
    if (x != 0) {
        all = written(std::fabs(x), without_sign(re));
        if (has_sign(x, re)) all = kMinus + all;
    }
    const bool minus_i = has_sign(y, im);
    if (number.both) {
        all = all + (x != 0 ? Written{sign("±"), " ± "}
                            : Written{{.kind = FormulaKind::Number, .text = "±"}, "±"});
    } else if (x != 0) {
        all = all + (minus_i ? Written{sign("−"), " - "} : Written{sign("+"), " + "});
    } else if (minus_i) {
        all = kMinus;
    }
    const Written i{name_formula(kImaginaryUnit), std::string(kImaginaryUnit)};
    return all + as_factor(std::fabs(y), without_sign(im)) + i;
}

}  // namespace

std::optional<ShownValue> shown_complex(const ComplexParts& number, bool decimal,
                                        const Formula* typed) {
    const auto exact_part = [decimal](double value, const std::optional<ExactNumber>& known) {
        return decimal ? std::nullopt : known ? known : find_exact(value);
    };
    std::optional<ExactNumber> re = exact_part(number.value.re, number.known_re);
    std::optional<ExactNumber> im = exact_part(number.value.im, number.known_im);
    const bool is_exact = re && im;
    if (!is_exact) re = im = std::nullopt;
    // What a copy gives: numbers that can be typed, so the two of −1 ± 2i one by one
    const auto copies = [&number](const std::optional<ExactNumber>& exact_re,
                                  const std::optional<ExactNumber>& exact_im) {
        ComplexParts one{.value = number.value};
        std::vector<std::string> texts{written(one, exact_re, exact_im).text};
        if (number.both) {
            one.value.im = -one.value.im;
            std::optional<ExactNumber> other = exact_im;
            if (other) {
                other->whole = -other->whole;
                other->times = -other->times;
            }
            texts.push_back(written(one, exact_re, other).text);
        }
        return texts;
    };
    const Written plain = written(number, std::nullopt, std::nullopt);
    const std::size_t numbers = number.both ? 2 : 1;
    ShownValue decimals{.formula = plain.formula,
                        .text = plain.text,
                        .copies = copies(std::nullopt, std::nullopt),
                        .numbers = numbers};
    const Written exact = written(number, re, im);
    const bool is_typed = typed != nullptr && same_formula(exact.formula, *typed);
    if (!is_exact || (is_whole(*re) && is_whole(*im))) {
        if (is_typed) return std::nullopt;
        return decimals;
    }
    if (is_typed) return decimals;
    const bool equal = shows_exactly(*re) && shows_exactly(*im);
    ShownValue shown{
        .formula = row({exact.formula, sign(equal ? "=" : "≈"), std::move(decimals.formula)}),
        .text = exact.text + (equal ? " = " : " ≈ ") + decimals.text,
        .copies = copies(re, im),
        .numbers = numbers};
    std::ranges::move(decimals.copies, std::back_inserter(shown.copies));
    return shown;
}

std::optional<ShownValue> shown_polar(const Complex& value, bool decimal, const Formula* typed) {
    const double size = std::hypot(value.re, value.im);
    const double angle = std::atan2(value.im, value.re);
    const std::optional<ExactNumber> exact_size = decimal ? std::nullopt : find_exact(size);
    std::optional<ExactNumber> turns = decimal ? std::nullopt : find_exact(angle);
    if (turns && turns->form != Form::Pi) turns.reset();  // 0.5i, not i/2
    const Written i{name_formula(kImaginaryUnit), std::string(kImaginaryUnit)};
    Written exponent;
    if (turns) {  // 3πi/4
        const std::int64_t times = std::llabs(turns->whole);
        exponent = {row({times_symbol(times, pi()), i.formula}),
                    (times == 1 ? "" : std::to_string(times)) + "π" + i.text};
        if (turns->below != 1) {
            exponent = {fraction(std::move(exponent.formula), whole_number(turns->below)),
                        exponent.text + "/" + std::to_string(turns->below)};
        }
    } else {
        exponent = as_factor(std::fabs(angle), std::nullopt) + i;
    }
    if (angle < 0) exponent = kMinus + exponent;
    const Written power{{.kind = FormulaKind::Power,
                         .parts = {{.kind = FormulaKind::Name, .text = "e"}, exponent.formula}},
                        exponent.text == i.text ? "e^i" : "e^(" + exponent.text + ")"};
    const Written polar = as_factor(size, exact_size) + power;
    if (typed != nullptr && same_formula(polar.formula, *typed)) return std::nullopt;
    const std::string_view relation = exact_size && turns ? "=" : "≈";
    return ShownValue{row({sign(relation), polar.formula}),
                      std::string(relation) + " " + polar.text,
                      {polar.text}};
}

std::optional<ShownValue> shown_point(double x, double y, bool decimal, const Formula& typed_x,
                                      const Formula& typed_y) {
    const auto point = [](const std::array<Formula, 2>& parts) {
        return parentheses(row({parts[0], {.kind = FormulaKind::Number, .text = ", "}, parts[1]}));
    };
    const auto says = [&](const std::array<Formula, 2>& parts) {
        return same_formula(parts[0], typed_x) && same_formula(parts[1], typed_y);
    };
    std::array<Formula, 2> decimals;
    std::array<Formula, 2> best;
    std::array<std::string, 2> decimal_texts;
    std::array<std::string, 2> best_texts;
    for (const std::size_t k : {0U, 1U}) {
        const double value = k == 0 ? x : y;
        decimals[k] = number_formula(value);
        decimal_texts[k] = expr::format_for_display(value);
        const std::optional<ExactNumber> exact = decimal ? std::nullopt : find_exact(value);
        best[k] = exact ? exact_formula(*exact) : decimals[k];
        best_texts[k] = exact ? exact_text(*exact) : decimal_texts[k];
    }
    if (says(decimals)) return std::nullopt;
    const auto text = [](const std::array<std::string, 2>& parts) {
        return "(" + parts[0] + ", " + parts[1] + ")";
    };
    const std::string as_decimals = text(decimal_texts);
    if (says(best)) return ShownValue{point(decimals), as_decimals, {as_decimals}};
    ShownValue shown{point(best), text(best_texts), {text(best_texts)}};
    if (as_decimals != shown.text) shown.copies.push_back(as_decimals);
    return shown;
}

namespace {

std::size_t count_letters(std::string_view text) {
    return static_cast<std::size_t>(std::ranges::count_if(
        text, [](char c) { return (static_cast<unsigned char>(c) & 0xC0U) != 0x80U; }));
}

// "[7, 11, 17, 27]"
std::string list_of(std::span<const std::string> texts) {
    std::string list = "[";
    for (const std::string& text : texts) {
        if (list.size() > 1) list += ", ";
        list += text;
    }
    return list + "]";
}
Formula list_of(std::span<const Formula> numbers) {
    std::vector<Formula> parts;
    for (const Formula& number : numbers) {
        if (!parts.empty()) parts.push_back({.kind = FormulaKind::Number, .text = ", "});
        parts.push_back(number);
    }
    return brackets(row(std::move(parts)));
}

// The most characters of a list that have room in one row of the sheet.
constexpr std::size_t kWidestList = 44;

// The decimals of a list, as many and with as many digits as there is room for.
struct ShownDecimals {
    std::vector<Formula> parts{};
    std::vector<std::string> texts{};
    std::size_t width = 2;  // in characters, with [ and ]
    bool rounded = false;
    bool cut = false;

    // Adds a number with so many digits, if there is room for it and for `more` characters. A whole
    // number keeps all of its digits up to a million.
    bool add(double number, int digits, std::size_t more = 0) {
        const bool whole = std::trunc(number) == number && std::abs(number) < 1e6;
        const double shown =
            whole ? number : std::strtod(std::format("{:.{}g}", number, digits).c_str(), nullptr);
        std::string text = expr::format_for_display(shown);
        const std::size_t added = count_letters(text) + (texts.empty() ? 0 : 2);
        if (width + added + more > kWidestList) return false;
        width += added;
        rounded = rounded || text != expr::format_for_display(number);
        parts.push_back(number_formula(shown));
        texts.push_back(std::move(text));
        return true;
    }
};

// The first numbers, …, and the last one.
ShownDecimals first_and_last(std::span<const double> numbers, int digits) {
    ShownDecimals last;
    last.add(numbers.back(), digits);
    ShownDecimals shown{.cut = true};
    shown.rounded = last.rounded;
    for (const double number : numbers.first(numbers.size() - 2)) {
        if (!shown.add(number, digits, last.width + 3)) break;  // "…, " and the last one
    }
    shown.parts.push_back({.kind = FormulaKind::Number, .text = "…"});
    shown.parts.push_back(std::move(last.parts.front()));
    shown.texts.push_back("…");
    shown.texts.push_back(std::move(last.texts.front()));
    return shown;
}

ShownDecimals shown_decimals(std::span<const double> numbers) {
    for (const int digits : {17, 6, 4}) {
        ShownDecimals shown;
        if (std::ranges::all_of(numbers, [&](double x) { return shown.add(x, digits); })) {
            return shown;
        }
    }
    if (numbers.size() < 3) {  // two very long numbers have room in no list
        ShownDecimals shown;
        for (const double number : numbers) shown.add(number, 4);
        return shown;
    }
    constexpr std::size_t kFew = 6;  // with the … and the last one
    ShownDecimals shown = first_and_last(numbers, 6);
    return shown.parts.size() < kFew ? first_and_last(numbers, 4) : shown;
}

}  // namespace

ShownList shown_list(std::span<const double> numbers, bool decimal, const Formula& typed) {
    std::vector<std::string> texts;
    for (const double number : numbers) texts.push_back(expr::format_for_display(number));
    const std::string copy = list_of(texts);
    const ShownDecimals found = shown_decimals(numbers);
    ShownValue decimals{.formula = list_of(found.parts), .text = list_of(found.texts)};
    ShownList list{.cut = found.cut};

    // The exact numbers, if there are some that are no whole numbers, and if all have room.
    std::vector<ExactNumber> exact;
    if (!decimal && numbers.size() <= kWidestList / 3 + 1) {
        for (const double number : numbers) {
            const std::optional<ExactNumber> same = find_exact(number);
            if (!same) break;
            exact.push_back(*same);
        }
    }
    const bool whole = std::ranges::all_of(exact, [](const ExactNumber& number) {
        return number.form == Form::Fraction && number.below == 1;
    });
    if (exact.size() == numbers.size() && !whole) {
        std::vector<Formula> formulas;
        texts.clear();
        for (const ExactNumber& number : exact) {
            formulas.push_back(exact_formula(number));
            texts.push_back(exact_text(number));
        }
        ShownValue shown{.formula = list_of(formulas), .text = list_of(texts)};
        shown.copies = {shown.text};
        const std::size_t width = count_letters(shown.text);
        if (width <= kWidestList && !same_formula(shown.formula, typed)) {
            const bool equal =
                !found.rounded && !found.cut && std::ranges::all_of(exact, shows_exactly);
            const std::string_view sign_between = equal ? "=" : "≈";
            const bool one_row = width + 3 + count_letters(decimals.text) <= kWidestList;
            Formula second = row({sign(sign_between), std::move(decimals.formula)});
            const std::string second_text = std::format("{} {}", sign_between, decimals.text);
            if (one_row) {
                shown.formula = row({std::move(shown.formula), std::move(second)});
                shown.text += " " + second_text;
                shown.copies.push_back(copy);
                list.rows = {std::move(shown)};
            } else {
                list.rows = {std::move(shown), {std::move(second), second_text, {copy}}};
            }
            return list;
        }
    }
    if (found.rounded) {
        decimals.formula = row({sign("≈"), std::move(decimals.formula)});
        decimals.text = "≈ " + decimals.text;
    }
    decimals.copies = {copy};
    list.rows = {std::move(decimals)};
    return list;
}

namespace {

// One number of a matrix, or the dots that stand for some.
struct ShownCell {
    Formula formula{};
    std::string text{};
    std::size_t width = 1;  // in characters

    static ShownCell dots(std::string_view sign) {
        return {{.kind = FormulaKind::Number, .text = std::string(sign)}, std::string(sign)};
    }
};

ShownCell exact_cell(const ExactNumber& number) {
    ShownCell cell{exact_formula(number), exact_text(number)};
    cell.width = count_letters(cell.text);
    if (number.form == Form::Fraction && number.below != 1) {  // one number above the other
        cell.width = std::max(std::to_string(std::abs(number.whole)).size(),
                              std::to_string(number.below).size()) +
                     (number.whole < 0 ? 1 : 0);
    }
    return cell;
}

// A whole number keeps all of its digits up to a million.
ShownCell decimal_cell(double number, int digits) {
    const bool whole = std::trunc(number) == number && std::abs(number) < 1e6;
    const double shown =
        whole ? number : std::strtod(std::format("{:.{}g}", number, digits).c_str(), nullptr);
    ShownCell cell{number_formula(shown), expr::format_for_display(shown)};
    cell.width = count_letters(cell.text);
    return cell;
}

// How many rows and columns of a matrix are shown, and whether dots come before the last one.
struct ShownCells {
    std::vector<ShownCell> cells{};
    std::size_t columns = 1;

    std::size_t rows() const { return cells.size() / columns; }
    // The most characters of each column, with two between them, and with [ and ]
    std::size_t width() const {
        std::size_t all = 2 * columns;
        for (std::size_t c = 0; c < columns; ++c) {
            std::size_t widest = 0;
            for (std::size_t k = c; k < cells.size(); k += columns) {
                widest = std::max(widest, cells[k].width);
            }
            all += widest;
        }
        return all;
    }
    // Only the first `first` rows or columns, dots, and the last one.
    ShownCells cut(std::size_t first, bool rows_are_cut) const {
        ShownCells shown{.columns = rows_are_cut ? columns : first + 2};
        for (std::size_t r = 0; r < rows(); ++r) {
            const bool left_out = rows_are_cut && r >= first && r + 1 < rows();
            if (left_out && r > first) continue;
            for (std::size_t c = 0; c < columns; ++c) {
                const bool column_left_out = !rows_are_cut && c >= first && c + 1 < columns;
                if (column_left_out && c > first) continue;
                shown.cells.push_back(left_out          ? ShownCell::dots("⋮")
                                      : column_left_out ? ShownCell::dots("…")
                                                        : cells[r * columns + c]);
            }
        }
        return shown;
    }

    Formula formula() const {
        std::vector<Formula> numbers;
        for (const ShownCell& cell : cells) numbers.push_back(cell.formula);
        return matrix(std::move(numbers), columns);
    }
    // "[2, 1; 1, -1]", and "[[2, 1]]" for only one row: [2, 1] is a list.
    std::string text() const {
        std::string all = rows() == 1 ? "[[" : "[";
        for (std::size_t k = 0; k < cells.size(); ++k) {
            if (k > 0) all += k % columns == 0 ? "; " : ", ";
            all += cells[k].text;
        }
        return all + (rows() == 1 ? "]]" : "]");
    }
};

}  // namespace

ShownMatrix shown_matrix(std::span<const double> numbers,
                         std::span<const std::optional<ExactNumber>> known, std::size_t columns,
                         bool decimal, const Formula& typed) {
    constexpr std::size_t kMostRows = 10;
    constexpr std::size_t kFirstRows = 8;
    const auto cells_of = [&](int digits) {
        ShownCells cells{.columns = columns};
        for (const double number : numbers) cells.cells.push_back(decimal_cell(number, digits));
        return cells;
    };
    const ShownCells all = cells_of(17);
    ShownMatrix shown;
    const auto show = [&](const ShownCells& cells) {
        shown.cut = cells.rows() > kMostRows || cells.columns < columns;
        const ShownCells kept =
            cells.rows() > kMostRows ? cells.cut(kFirstRows, true) : ShownCells(cells);
        shown.value.formula = kept.formula();
        shown.value.text = kept.text();
    };

    const auto is_whole = [](const std::optional<ExactNumber>& number) {
        return number->form == Form::Fraction && number->below == 1;
    };
    if (std::ranges::all_of(known, [](const auto& number) { return number.has_value(); }) &&
        !std::ranges::all_of(known, is_whole)) {
        ShownCells exact{.columns = columns};
        for (const std::optional<ExactNumber>& number : known) {
            exact.cells.push_back(exact_cell(*number));
        }
        if (!decimal) shown.value.copies.push_back(exact.text());
        if (!decimal && exact.width() <= kWidestList && !same_formula(exact.formula(), typed)) {
            shown.value.copies.push_back(all.text());
            show(exact);
            return shown;
        }
    }
    shown.value.copies.push_back(all.text());
    ShownCells fewer = all;
    for (const int digits : {6, 4}) {
        if (fewer.width() > kWidestList) fewer = cells_of(digits);
    }
    const bool rounded =
        !std::ranges::equal(fewer.cells, all.cells, {}, &ShownCell::text, &ShownCell::text);
    if (fewer.width() > kWidestList && columns > 3) {
        std::size_t first = columns - 2;
        while (first > 1 && fewer.cut(first, false).width() > kWidestList) --first;
        fewer = fewer.cut(first, false);
    }
    show(fewer);
    if (rounded) {
        shown.value.formula = row({sign("≈"), std::move(shown.value.formula)});
        shown.value.text = "≈ " + shown.value.text;
    }
    return shown;
}

std::optional<std::string> exact_label(double value) {
    const std::optional<ExactNumber> exact = find_exact(value);
    if (!exact) return std::nullopt;
    const std::optional<int> digits = digits_of(*exact);
    if (digits && *digits <= 6) return std::nullopt;
    return exact_text(*exact, true);
}

std::string shown_number(double value) {
    constexpr std::ptrdiff_t kLongest = 7;
    if (std::optional<std::string> exact = exact_label(value)) {
        const auto letters = std::ranges::count_if(
            *exact, [](char c) { return (static_cast<unsigned char>(c) & 0xC0U) != 0x80U; });
        if (letters <= kLongest) return *exact;
    }
    std::string text;
    for (const char c : expr::format_for_display(value)) {
        text += c == '-' ? std::string_view("−") : std::string_view(&c, 1);
    }
    return text;
}

std::string shown_number(const Complex& value) {
    if (value.is_real()) return shown_number(value.re);
    const double size = std::fabs(value.im);
    std::string text = value.re == 0 ? "" : shown_number(value.re);
    if (value.im < 0) text += text.empty() ? "−" : " − ";
    if (value.im > 0 && !text.empty()) text += " + ";
    if (size == 1) return text + "i";
    const std::string times = shown_number(size);
    const bool is_sum = times.contains(" + ") || times.contains(" − ");
    if (is_sum) return std::format("{}({}) i", text, times);
    return text + times + (has_only_digits(times) ? "i" : " i");
}

}  // namespace calc::sheet
