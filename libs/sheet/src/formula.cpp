#include "calc/sheet/formula.hpp"

#include <algorithm>
#include <cstddef>
#include <utility>

#include "calc/expr/display.hpp"
#include "calc/expr/utf8.hpp"
#include "calc/sheet/derivative.hpp"
#include "calc/sheet/evaluator.hpp"
#include "calc/sheet/special.hpp"
#include "names.hpp"

namespace calc::sheet {
namespace {

Formula text(FormulaKind kind, std::string_view characters) {
    return {.kind = kind, .text = std::string(characters)};
}
Formula group(FormulaKind kind, std::vector<Formula> parts) {
    return {.kind = kind, .parts = std::move(parts)};
}

// Digits such as "2.50" or "1.5e-20": the second one as 1.5 × 10^−20.
Formula digits_formula(std::string_view digits) {
    const std::size_t e = digits.find_first_of("eE");
    if (e == std::string_view::npos) {
        return digits.starts_with('-') ? row({text(FormulaKind::Number, "−"),
                                              text(FormulaKind::Number, digits.substr(1))})
                                       : text(FormulaKind::Number, digits);
    }
    std::string_view exponent = digits.substr(e + 1);
    if (exponent.starts_with('+')) exponent.remove_prefix(1);
    Formula ten =
        group(FormulaKind::Power, {text(FormulaKind::Number, "10"), digits_formula(exponent)});
    return row({digits_formula(digits.substr(0, e)), sign("×"), std::move(ten)});
}

bool is_number(const Expression& e) { return e.kind == Kind::Number; }
bool is_sum(const Expression& e) { return e.kind == Kind::Add || e.kind == Kind::Subtract; }

// A name that is set as several letters, such as radius. Next to another name it needs room.
bool is_word(const Expression& e) {
    if (e.kind != Kind::Variable && e.kind != Kind::Parameter) return false;
    const Formula name = name_formula(e.name);
    return name.kind == FormulaKind::Name && std::ranges::count_if(name.text, [](char byte) {
                                                 return !expr::is_continuation_byte(byte);
                                             }) > 1;
}

// What a product starts with on its left, and ends with on its right.
const Expression& first_factor(const Expression& e) {
    if (const Expression* const angle = degrees_of(e)) return first_factor(*angle);  // 30°
    const bool factorial = e.kind == Kind::Special && e.special->id == SpecialId::Factorial;
    if (e.kind == Kind::Multiply || e.kind == Kind::Power || factorial) {
        return first_factor(*e.parts[0]);
    }
    return e;
}
const Expression& last_factor(const Expression& e) {
    if (e.kind == Kind::Multiply) return last_factor(*e.parts[1]);
    if (e.kind == Kind::Power)
        return e.parts[0]->kind == Kind::Number ? e : last_factor(*e.parts[0]);
    if (e.kind == Kind::Negate) return last_factor(*e.parts[0]);
    return e;
}

// Set as 2 × 10^5
bool is_scientific(const Expression& e) { return is_number(e) && e.name.contains('e'); }

bool is_whole_number(const Expression& e) {
    return is_number(e) && std::ranges::all_of(e.name, [](char c) { return c >= '0' && c <= '9'; });
}

class Typesetter {
  public:
    // In an exponent there is no room for a fraction with a line: x^(1/3) is set as x^1/3.
    explicit Typesetter(bool raised) : raised_(raised) {}

    Formula formula(const Expression& e) const {
        switch (e.kind) {
            case Kind::Number:
                return digits_formula(e.name);
            case Kind::Constant:
                return e.builtin->id == expr::Builtin::Pi
                           ? text(FormulaKind::Number, "π")
                           : text(FormulaKind::Name, e.builtin->name);
            case Kind::Ans:
                return text(FormulaKind::Function, "Ans");
            case Kind::Complex:
                return e.name == kAns ? text(FormulaKind::Function, "Ans") : name_formula(e.name);
            case Kind::Variable:
            case Kind::Parameter:
            case Kind::Column:
            case Kind::NamedList:
            case Kind::NamedMatrix:
                return name_formula(e.name);
            case Kind::Negate:
                return row({text(FormulaKind::Number, "−"),
                            in_parentheses(*e.parts[0], is_sum(*e.parts[0]) || negative(e, 0))});
            case Kind::Add:
            case Kind::Subtract:
                return sum(e);
            case Kind::Multiply:
                return product(e);
            case Kind::Divide:
                return quotient(e);
            case Kind::Power:
                return power(e);
            case Kind::Builtin:
                return builtin(e);
            case Kind::Call:
                if (is_bare_call(e)) return function_name(e.name);
                return row({function_name(e.name), arguments(e)});
            case Kind::Derivative:
                return row({parentheses(formula(*e.parts[0])), primes(e.name.size())});
            case Kind::Special:
                return special(e);
            case Kind::Integral:
                return group(
                    FormulaKind::Integral,
                    {formula(*e.parts[1]), formula(*e.parts[2]),
                     in_parentheses(*e.parts[0], is_sum(*e.parts[0])), name_formula(e.name)});
            case Kind::List:
                return list(e);
            case Kind::Dots:
                return text(FormulaKind::Number, "…");
            case Kind::Index: {
                const Expression& place = *e.parts[1];
                return row(
                    {in_parentheses(*e.parts[0], !stands_alone(*e.parts[0])),
                     brackets(place.kind == Kind::List ? with_commas(place) : formula(place))});
            }
        }
        return {};  // not reached
    }

  private:
    // Whether a [2] or a ! behind it belongs to all of it, without parentheses.
    static bool stands_alone(const Expression& e) {
        switch (e.kind) {
            case Kind::Number:
            case Kind::Variable:
            case Kind::Parameter:
            case Kind::Ans:
            case Kind::Complex:
            case Kind::Call:
            case Kind::List:
            case Kind::Index:
            case Kind::NamedList:
            case Kind::NamedMatrix:
                return true;
            default:
                return false;
        }
    }

    // [3, 5, 8], or the matrix [2, 1; 1, -1]
    Formula list(const Expression& e) const {
        const std::size_t columns = e.parts[0]->parts.size();
        bool rows = true;
        bool same = !raised_;  // in an exponent there is no room for rows
        for (const ExpressionPtr& part : e.parts) {
            rows = rows && part->kind == Kind::List;
            same = same && part->parts.size() == columns &&
                   !std::ranges::contains(part->parts, Kind::Dots, &Expression::kind);
        }
        if (!rows) return brackets(with_commas(e));
        std::vector<Formula> numbers;
        for (const ExpressionPtr& part : e.parts) {
            if (!same) {  // [u; 1, 2, 3]
                if (!numbers.empty()) numbers.push_back(text(FormulaKind::Number, "; "));
                numbers.push_back(with_commas(*part));
                continue;
            }
            for (const ExpressionPtr& number : part->parts) numbers.push_back(formula(*number));
        }
        return same ? matrix(std::move(numbers), columns) : brackets(row(std::move(numbers)));
    }

    // The parts one after the other, with commas.
    Formula with_commas(const Expression& e) const {
        std::vector<Formula> parts;
        for (const ExpressionPtr& part : e.parts) {
            if (!parts.empty()) parts.push_back(text(FormulaKind::Number, ", "));
            parts.push_back(formula(*part));
        }
        return row(std::move(parts));
    }

    // The ' of f'(x) are set as primes.
    static Formula primes(std::size_t count) {
        std::string signs;
        for (std::size_t i = 0; i < count; ++i) signs += "′";
        return text(FormulaKind::Number, signs);
    }

    // f, or f′ for its derivative.
    static Formula function_name(std::string_view name) {
        const DerivativeName split = split_derivative_name(name);
        const Formula function = name_formula(is_curve_of_y(split.function) ? "y" : split.function);
        if (split.order == 0) return function;
        return row({function, primes(split.order)});
    }

    // y and y′ are set without the (x), as in a textbook.
    static bool is_bare_call(const Expression& e) {
        return e.kind == Kind::Call && is_curve_of_y(e.name) && e.parts[0]->kind == Kind::Parameter;
    }

    // 5!, 10 nCr 3 as a binomial, ₁₀P₃, or P(85 < X ≤ 115)
    // Whether it is written as A^T, and not as transpose(A).
    static bool is_raised_t(const Expression& e) {
        return e.special->id == SpecialId::Transposed && !e.name.empty();
    }

    Formula special(const Expression& e) const {
        if (is_raised_t(e)) {
            return group(
                FormulaKind::Power,
                {in_parentheses(*e.parts[0], !stands_alone(*e.parts[0])), name_formula(e.name)});
        }
        if (e.special->id == SpecialId::Factorial) {
            const Expression& n = *e.parts[0];
            return row({in_parentheses(n, !stands_alone(n)), text(FormulaKind::Number, "!")});
        }
        if (!raised_ && (e.special->id == SpecialId::Combinations || is_lowered_choice(e))) {
            const Typesetter small(true);  // in the small rows of ₁₀P₃ there is no fraction
            const Typesetter& inner = is_lowered_choice(e) ? small : *this;
            return {.kind = FormulaKind::Choice,
                    .text = is_lowered_choice(e) ? "P" : "C",
                    .parts = {inner.formula(*e.parts[0]), inner.formula(*e.parts[1])}};
        }
        std::vector<Formula> inside;
        for (const WrittenPart& piece : written_parts(e)) {
            if (piece.part != nullptr) {
                inside.push_back(formula(*piece.part));
            } else if (piece.sign == ",") {
                inside.push_back(text(FormulaKind::Number, ", "));
            } else {
                inside.push_back(piece.sign.empty() ? name_formula(e.name) : sign(piece.sign));
            }
        }
        const bool quartile =
            e.special->id == SpecialId::LowerQuartile || e.special->id == SpecialId::UpperQuartile;
        return row({quartile ? name_formula(e.special->name) : chance_formula(e.special->name),
                    parentheses(row(std::move(inside)))});
    }

    // ₁₀P₃, which starts and ends with small numbers.
    static bool is_lowered_choice(const Expression& e) {
        return e.kind == Kind::Special && e.special->id == SpecialId::Permutations;
    }

    // Whether this starts with the name of a function, as sin(x) and normalpdf(x) do.
    static bool starts_with_function(const Expression& e) {
        return e.kind == Kind::Builtin || (e.kind == Kind::Special && e.special->name.size() > 1 &&
                                           e.special->id != SpecialId::Combinations);
    }

    static bool negative(const Expression& e, std::size_t part) {
        return e.parts[part]->kind == Kind::Negate;
    }

    Formula in_parentheses(const Expression& e, bool needed = true) const {
        return needed ? parentheses(formula(e)) : formula(e);
    }

    Formula arguments(const Expression& e) const { return parentheses(with_commas(e)); }

    Formula sum(const Expression& e) const {
        const bool minus = e.kind == Kind::Subtract;
        const bool wrap = negative(e, 1) || (minus && is_sum(*e.parts[1]));
        return row(
            {formula(*e.parts[0]), sign(minus ? "−" : "+"), in_parentheses(*e.parts[1], wrap)});
    }

    // 2x, 2 · 3, a · (−2), x sin(x) and length · width.
    Formula product(const Expression& e) const {
        const Expression& left = *e.parts[0];
        const Expression& right = *e.parts[1];
        const Expression& before = last_factor(left);
        const Expression& after = first_factor(right);
        std::vector<Formula> parts{in_parentheses(left, is_sum(left))};
        // y′ · (x + 1), because y′(x + 1) is y′ at x + 1
        const bool like_call = is_bare_call(before) && (is_sum(right) || negative(e, 1));
        // 2 · [3, 5], because a[3, 5] is some of the numbers of a list, and ∫ x dx · r
        if (is_number(after) || after.kind == Kind::Divide || after.kind == Kind::Negate ||
            after.kind == Kind::List || (is_word(before) && is_word(after)) || like_call ||
            is_lowered_choice(after) || before.kind == Kind::Integral) {
            parts.push_back(sign("·"));
        } else if (!is_sum(right) && (starts_with_function(after) || after.kind == Kind::Ans ||
                                      starts_with_function(before) || is_word(before) ||
                                      is_word(after) || is_scientific(before))) {
            parts.push_back(text(FormulaKind::Space, ""));
        }
        parts.push_back(in_parentheses(right, is_sum(right) || negative(e, 1)));
        return row(std::move(parts));
    }

    Formula quotient(const Expression& e) const {
        if (const Expression* const angle = degrees_of(e)) {  // 30°
            const bool wrap = is_sum(*angle) || angle->kind == Kind::Multiply ||
                              angle->kind == Kind::Divide || angle->kind == Kind::Negate;
            return row({in_parentheses(*angle, wrap), text(FormulaKind::Number, "°")});
        }
        const Expression& above = *e.parts[0];
        const Expression& below = *e.parts[1];
        if (!raised_) return group(FormulaKind::Fraction, {formula(above), formula(below)});
        const bool wrap = is_sum(below) || below.kind == Kind::Multiply ||
                          below.kind == Kind::Divide || below.kind == Kind::Negate;
        return row({in_parentheses(above, is_sum(above)), text(FormulaKind::Number, "/"),
                    in_parentheses(below, wrap)});
    }

    Formula power(const Expression& e) const {
        const Expression& base = *e.parts[0];
        Formula exponent = Typesetter(true).formula(*e.parts[1]);
        // sin²(x) for (sin(x))²
        if (base.kind == Kind::Builtin && has_plain_name(base) && is_whole_number(*e.parts[1])) {
            return row({group(FormulaKind::Power, {text(FormulaKind::Function, base.builtin->name),
                                                   std::move(exponent)}),
                        arguments(base)});
        }
        const bool alone = (is_number(base) && !is_scientific(base)) ||  // (2 × 10^5)^2
                           base.kind == Kind::Constant || base.kind == Kind::Variable ||
                           base.kind == Kind::Parameter || base.kind == Kind::Ans ||
                           base.kind == Kind::Complex || base.kind == Kind::Call ||
                           base.kind == Kind::List ||
                           (base.kind == Kind::Index && base.from == e.from) ||  // (a[3])^2
                           base.kind == Kind::NamedList || base.kind == Kind::NamedMatrix ||
                           (base.kind == Kind::Special && !is_lowered_choice(base) &&
                            !is_raised_t(base) && base.special->id != SpecialId::Factorial) ||
                           (base.kind == Kind::Builtin &&
                            (has_plain_name(base) || base.builtin->id == expr::Builtin::Abs));
        return group(FormulaKind::Power, {in_parentheses(base, !alone), std::move(exponent)});
    }

    // Whether a function is written with its name, and not with a sign such as √ or with the ⁻¹ of
    // sin⁻¹.
    static bool has_plain_name(const Expression& e) {
        switch (e.builtin->id) {
            case expr::Builtin::Ln:
            case expr::Builtin::Log:
            case expr::Builtin::Sin:
            case expr::Builtin::Cos:
            case expr::Builtin::Tan:
                return true;
            default:
                return false;
        }
    }

    Formula inverse(const Expression& e, std::string_view function) const {
        Formula minus_one = row({text(FormulaKind::Number, "−"), text(FormulaKind::Number, "1")});
        return row({group(FormulaKind::Power,
                          {text(FormulaKind::Function, function), std::move(minus_one)}),
                    arguments(e)});
    }

    Formula builtin(const Expression& e) const {
        switch (e.builtin->id) {
            case expr::Builtin::Sqrt:
                return group(FormulaKind::Root, {formula(*e.parts[0])});
            case expr::Builtin::Cbrt:
                return group(FormulaKind::Root,
                             {formula(*e.parts[0]), text(FormulaKind::Number, "3")});
            case expr::Builtin::Root:
                return group(FormulaKind::Root,
                             {formula(*e.parts[0]), Typesetter(true).formula(*e.parts[1])});
            case expr::Builtin::Abs:
                return group(FormulaKind::Absolute, {formula(*e.parts[0])});
            case expr::Builtin::Exp:
                return group(FormulaKind::Power,
                             {text(FormulaKind::Name, "e"), Typesetter(true).formula(*e.parts[0])});
            case expr::Builtin::Asin:
                return inverse(e, "sin");
            case expr::Builtin::Acos:
                return inverse(e, "cos");
            case expr::Builtin::Atan:
                return inverse(e, "tan");
            default:
                return row({text(FormulaKind::Function, e.builtin->name), arguments(e)});
        }
    }

    bool raised_;
};

}  // namespace

Formula row(std::vector<Formula> parts) {
    if (parts.size() == 1) return std::move(parts.front());
    return group(FormulaKind::Row, std::move(parts));
}
Formula sign(std::string_view characters) { return text(FormulaKind::Operator, characters); }
Formula parentheses(Formula inside) {
    std::vector<Formula> parts;
    parts.push_back(std::move(inside));
    return group(FormulaKind::Parentheses, std::move(parts));
}
Formula brackets(Formula inside) {
    std::vector<Formula> parts;
    parts.push_back(std::move(inside));
    return group(FormulaKind::Brackets, std::move(parts));
}

Formula matrix(std::vector<Formula> numbers, std::size_t columns) {
    return {
        .kind = FormulaKind::Matrix, .text = std::to_string(columns), .parts = std::move(numbers)};
}

Formula formula_of(const Expression& expression) { return Typesetter(false).formula(expression); }
Formula low_formula_of(const Expression& expression) {
    return Typesetter(true).formula(expression);
}

Formula name_formula(std::string_view name) {
    const NameParts parts = parts_of_name(name);
    Formula main = text(FormulaKind::Name, parts.greek.empty() ? parts.main : parts.greek);
    if (parts.lowered.empty()) return main;
    const bool digits = parts.lowered.find_first_not_of("0123456789") == std::string_view::npos;
    return group(
        FormulaKind::Subscript,
        {std::move(main), text(digits ? FormulaKind::Number : FormulaKind::Name, parts.lowered)});
}

Formula chance_formula(std::string_view name) {
    const bool letter = name.size() == 1 || name == "χ²";
    return text(letter ? FormulaKind::Name : FormulaKind::Function, name);
}

Formula number_formula(double value) { return digits_formula(expr::format_for_display(value)); }

std::string latex(const Formula& formula) {
    const auto part = [&formula](std::size_t i) { return latex(formula.parts[i]); };
    switch (formula.kind) {
        case FormulaKind::Row: {
            std::string all;
            for (const Formula& piece : formula.parts) all += latex(piece);
            return all;
        }
        case FormulaKind::Number:
            if (formula.text == "…") return "\\ldots ";
            return formula.text == "π" ? "\\pi " : formula.text == "−" ? "-" : formula.text;
        case FormulaKind::Name: {
            const std::string_view greek = greek_word(formula.text);
            if (!greek.empty()) return "\\" + std::string(greek) + " ";
            return formula.text.size() == 1 ? formula.text : "\\mathrm{" + formula.text + "}";
        }
        case FormulaKind::Function:
            return "\\operatorname{" + formula.text + "}";
        case FormulaKind::Operator:
            if (formula.text == "−") return " - ";
            if (formula.text == "·") return " \\cdot ";
            if (formula.text == "×") return " \\times ";
            return " " + formula.text + " ";
        case FormulaKind::Space:
            return "\\,";
        case FormulaKind::Fraction:
            return "\\frac{" + part(0) + "}{" + part(1) + "}";
        case FormulaKind::Power:
            return part(0) + "^{" + part(1) + "}";
        case FormulaKind::Subscript:
            return part(0) + "_{" + part(1) + "}";
        case FormulaKind::Root:
            return formula.parts.size() == 1 ? "\\sqrt{" + part(0) + "}"
                                             : "\\sqrt[" + part(1) + "]{" + part(0) + "}";
        case FormulaKind::Choice:
            if (formula.text == "P") return "{}_{" + part(0) + "}P_{" + part(1) + "}";
            return "\\binom{" + part(0) + "}{" + part(1) + "}";
        case FormulaKind::Parentheses:
            return "(" + part(0) + ")";
        case FormulaKind::Brackets:
            return "[" + part(0) + "]";
        case FormulaKind::Absolute:
            return "|" + part(0) + "|";
        case FormulaKind::Text:
            return "\\text{" + formula.text + "}";
        case FormulaKind::Integral:
            return "\\int_{" + part(0) + "}^{" + part(1) + "} " + part(2) + " \\,d" + part(3);
        case FormulaKind::System: {
            std::string rows;
            for (std::size_t i = 0; i < formula.parts.size(); ++i) {
                rows += (i == 0 ? "" : " \\\\ ") + part(i);
            }
            return "\\begin{cases}" + rows + "\\end{cases}";
        }
        case FormulaKind::Matrix: {
            const std::size_t columns = std::stoul(formula.text);
            std::string numbers;
            for (std::size_t i = 0; i < formula.parts.size(); ++i) {
                numbers += (i == 0 ? "" : i % columns == 0 ? " \\\\ " : " & ") + part(i);
            }
            return "\\begin{bmatrix}" + numbers + "\\end{bmatrix}";
        }
    }
    return {};  // not reached
}

}  // namespace calc::sheet
