// Formulas for other programs (docs/07-mac-app.md, section 3, step 24): LaTeX, and MathML, which
// Word turns into an equation.
#include <algorithm>
#include <array>
#include <cstddef>
#include <format>
#include <iterator>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "calc/expr/utf8.hpp"
#include "calc/sheet/formula.hpp"
#include "names.hpp"

namespace calc::sheet {
namespace {

using Pair = std::pair<std::string_view, std::string_view>;

// Signs that LaTeX has a command for
constexpr auto kCommands = std::to_array<Pair>(
    {{"−", "-"},        {"·", "\\cdot"},      {"×", "\\times"},     {"±", "\\pm"},
     {"≈", "\\approx"}, {"≠", "\\neq"},       {"≤", "\\leq"},       {"≥", "\\geq"},
     {"∼", "\\sim"},    {"∈", "\\in"},        {"ℤ", "\\mathbb{Z}"}, {"π", "\\pi"},
     {"…", "\\ldots"},  {"°", "^{\\circ}"},   {"′", "'"},           {"χ²", "\\chi^{2}"},
     {"x̄", "\\bar{x}"}, {"ħ", "\\hbar"},      {"%", "\\%"},         {"$", "\\$"},
     {"#", "\\#"},      {"&", "\\&"},         {"_", "\\_"},         {"{", "\\{"},
     {"}", "\\}"},      {"\\", "\\backslash"}});
// Functions that it knows by their names
constexpr auto kNamed = std::to_array<std::string_view>(
    {"sin", "cos", "tan", "ln", "log", "exp", "arg", "det", "min", "max"});

bool is_letter(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }
bool is_digit(char c) { return c >= '0' && c <= '9'; }

// Whether the text ends with a command such as \pi, which needs a space before a letter.
bool ends_with_command(std::string_view text) {
    std::size_t k = text.size();
    while (k > 0 && is_letter(text[k - 1])) --k;
    return k > 0 && k < text.size() && text[k - 1] == '\\';
}

// Puts one piece of LaTeX behind another: \cos x, \sin 30.
void add(std::string& text, std::string_view piece) {
    const bool is_sign = piece.empty() || !(is_letter(piece.front()) || is_digit(piece.front()));
    if (!is_sign && ends_with_command(text)) text += ' ';
    text += piece;
}

// How many bytes the first sign of the text has.
std::size_t first_sign(std::string_view text) {
    std::size_t length = 1;
    while (length < text.size() && expr::is_continuation_byte(text[length])) ++length;
    return length;
}

// The text with its signs as commands, one by one: "x̄" is two signs for a computer.
std::string with_commands(std::string_view text) {
    std::string all;
    while (!text.empty()) {
        const auto* found = std::ranges::find_if(
            kCommands, [text](const Pair& command) { return text.starts_with(command.first); });
        const bool is_known = found != kCommands.end();
        const std::size_t length = is_known ? found->first.size() : first_sign(text);
        add(all, is_known ? found->second : text.substr(0, length));
        text.remove_prefix(length);
    }
    return all;
}

// Higher than a line of text, so that its parentheses are higher, too.
bool is_tall(const Formula& formula) {
    switch (formula.kind) {
        case FormulaKind::Fraction:
        case FormulaKind::Integral:
        case FormulaKind::System:
        case FormulaKind::Lines:
        case FormulaKind::Matrix:
            return true;
        case FormulaKind::Choice:
            return formula.text != "P";
        default:
            return std::ranges::any_of(formula.parts, is_tall);
    }
}

std::string joined(const std::vector<Formula>& parts, std::string_view between,
                   std::string_view before = "") {
    std::string all;
    for (const Formula& part : parts) {
        all += all.empty() ? "" : between;
        all += before;
        all += latex(part);
    }
    return all;
}

// The base of a power, or the name before something lowered: TeX takes only one sign for it, and
// does not allow x^2^3.
std::string as_base(const Formula& formula) {
    const std::string text = latex(formula);
    const bool has_script = formula.kind != FormulaKind::Parentheses && text.contains('^');
    return has_script ? "{" + text + "}" : text;
}

// sin, or sin² in sin²(x)
bool is_function(const Formula& formula) {
    return formula.kind == FormulaKind::Function ||
           (formula.kind == FormulaKind::Power && is_function(formula.parts[0]));
}

// A space beside the name of a function. TeX and Word leave one there themselves.
bool is_space_beside_function(std::span<const Formula> parts, std::size_t i) {
    if (parts[i].kind != FormulaKind::Space) return false;
    return (i > 0 && is_function(parts[i - 1])) ||
           (i + 1 < parts.size() && is_function(parts[i + 1]));
}

std::string row_as_latex(const std::vector<Formula>& parts) {
    std::string all;
    for (std::size_t i = 0; i < parts.size(); ++i) {
        if (!is_space_beside_function(parts, i)) add(all, latex(parts[i]));
    }
    return all;
}

// θ and Δx, for which LaTeX has \theta and \Delta x, and radius, which is one word
std::string name_as_latex(std::string_view name) {
    const std::string signs = with_commands(name);
    if (signs != name) return signs;  // x̄ and χ²
    // The letters of other alphabets, as in 速度, are not known where there are formulas.
    const auto is_foreign = [](std::string_view text) {
        return !text.empty() && static_cast<unsigned char>(text[0]) >= 0x80 &&
               greek_word(text.substr(0, first_sign(text))).empty();
    };
    std::string all;
    while (!name.empty()) {
        std::size_t length = 0;
        while (length < name.size() && is_letter(name[length])) ++length;
        if (length > 0) {
            const std::string letters(name.substr(0, length));
            add(all, length > 1 ? "\\mathit{" + letters + "}" : letters);
        } else if (is_foreign(name)) {
            while (is_foreign(name.substr(length))) length += first_sign(name.substr(length));
            add(all, "\\text{" + std::string(name.substr(0, length)) + "}");
        } else {
            length = first_sign(name);
            const std::string_view sign = name.substr(0, length);
            const std::string_view greek = greek_word(sign);
            add(all, greek.empty() ? sign : "\\" + std::string(greek));
        }
        name.remove_prefix(length);
    }
    return all;
}

std::string function_as_latex(const std::string& name) {
    if (std::ranges::contains(kNamed, name)) return "\\" + name;
    return "\\operatorname{" + with_commands(name) + "}";
}

// Words have no commands of formulas, such as \approx.
std::string words_as_latex(std::string_view words) {
    std::string all;
    for (const char c : words) {
        if (std::string_view("%$#&_{}").contains(c)) all += '\\';
        switch (c) {
            case '\\':
                all += "\\textbackslash{}";
                break;
            case '~':
                all += "\\textasciitilde{}";
                break;
            case '^':
                all += "\\textasciicircum{}";
                break;
            default:
                all += c;
        }
    }
    return all;
}

std::string between_signs(const Formula& inside, std::string_view open, std::string_view close) {
    const std::string text = latex(inside);
    if (!is_tall(inside)) return std::format("{}{}{}", open, text, close);
    return std::format("\\left{} {} \\right{}", open, text, close);
}

// ---- MathML ----

// One after the other. An element that takes a certain number of parts, such as mfrac, needs
// one(elements) for each of them.
using Elements = std::vector<std::string>;

std::string element(std::string_view name, std::string_view inside,
                    std::string_view attributes = "") {
    return std::format("<{}{}{}>{}</{}>", name, attributes.empty() ? "" : " ", attributes, inside,
                       name);
}

std::string escaped(std::string_view text) {
    std::string all;
    for (const char c : text) {
        switch (c) {
            case '&':
                all += "&amp;";
                break;
            case '<':
                all += "&lt;";
                break;
            case '>':
                all += "&gt;";
                break;
            default:
                all += c;
        }
    }
    return all;
}

std::string all_of(const Elements& elements) {
    std::string all;
    for (const std::string& each : elements) all += each;
    return all;
}

std::string grouped(const Elements& elements) { return element("mrow", all_of(elements)); }
std::string one(const Elements& elements) {
    return elements.size() == 1 ? elements[0] : grouped(elements);
}

std::string sign_element(std::string_view text) { return element("mo", escaped(text)); }

// Word leaves out <mspace>.
const std::string kThinSpace = element("mtext", "\u2009");

const std::string kLeftMarks = "<maligngroup/><malignmark/>";

Elements elements_of(const Formula& formula);
std::string system_element(const std::vector<Formula>& equations, bool marked);
std::string one(const Formula& formula) { return one(elements_of(formula)); }

// What is inside has a group of its own: Word would take the + of (a + b) for what separates the
// parts of a list.
std::string fenced(const Formula& inside, std::string_view open, std::string_view close) {
    return grouped({sign_element(open), grouped(elements_of(inside)), sign_element(close)});
}

// Digits and signs, such as "2.5", "(−" or ", "
Elements number_elements(std::string_view text) {
    const auto is_of_number = [](char c) { return is_digit(c) || c == '.'; };
    Elements elements;
    while (!text.empty()) {
        std::size_t length = 1;
        if (is_of_number(text[0])) {
            while (length < text.size() && is_of_number(text[length])) ++length;
            elements.push_back(element("mn", text.substr(0, length)));
        } else {
            while (length < text.size() && expr::is_continuation_byte(text[length])) ++length;
            const std::string_view sign = text.substr(0, length);
            if (sign == "π" || sign == "ℤ" || sign == "°") {  // no space beside it
                elements.push_back(element("mi", sign, "mathvariant=\"normal\""));
            } else if (sign != " ") {
                elements.push_back(sign_element(sign));
            }
        }
        text.remove_prefix(length);
    }
    return elements;
}

// How many formulas after parts[i], a function, are what it is taken of: (x) in sin(x), and the
// space and 30° in sin 30° + 1.
std::size_t argument_size(std::span<const Formula> parts, std::size_t i) {
    std::size_t end = i + 1;
    if (end == parts.size()) return 0;
    if (parts[end].kind == FormulaKind::Parentheses) return 1;
    if (parts[end].kind != FormulaKind::Space) return 0;
    while (end < parts.size() && parts[end].kind != FormulaKind::Operator &&
           !is_function(parts[end])) {
        ++end;
    }
    if (parts[end - 1].kind == FormulaKind::Space) --end;  // before another function
    return end - i - 1;
}

Elements row_elements(std::span<const Formula> parts) {
    // Nobody sees this sign. It says that what follows is what the function is taken of.
    static const std::string kOfFunction = sign_element("\u2061");
    Elements elements;
    for (std::size_t i = 0; i < parts.size(); ++i) {
        if (is_space_beside_function(parts, i)) continue;
        const std::size_t size = is_function(parts[i]) ? argument_size(parts, i) : 0;
        if (size == 0) {
            std::ranges::move(elements_of(parts[i]), std::back_inserter(elements));
            continue;
        }
        std::span<const Formula> argument = parts.subspan(i + 1, size);
        if (argument[0].kind == FormulaKind::Space) argument = argument.subspan(1);
        elements.push_back(grouped({one(parts[i]), kOfFunction, one(row_elements(argument))}));
        i += size;
    }
    return elements;
}

// Rows with `columns` formulas in each
std::string matrix_element(const std::vector<Formula>& cells, std::size_t columns) {
    std::string rows;
    for (std::size_t i = 0; i < cells.size(); i += columns) {
        std::string row;
        for (std::size_t k = i; k < std::min(i + columns, cells.size()); ++k) {
            row += element("mtd", all_of(elements_of(cells[k])));
        }
        rows += element("mtr", row);
    }
    return element("mtable", rows);
}

// Formulas one below the other, on the left. Word sets them in the middle without the two marks,
// which it writes itself for rows that begin at the same place. It does not understand them in a
// system that is itself such a row.
std::string lines_element(const std::vector<Formula>& lines, bool marked) {
    std::string rows;
    for (const Formula& line : lines) {
        const bool is_system = line.kind == FormulaKind::System;
        const std::string inside =
            is_system ? system_element(line.parts, false) : all_of(elements_of(line));
        rows +=
            element("mtr", element("mtd", element("mrow", (marked ? kLeftMarks : "") + inside)));
    }
    return element("mtable", rows, "columnalign=\"left\"");
}
std::string system_element(const std::vector<Formula>& equations, bool marked) {
    return grouped({sign_element("{"), lines_element(equations, marked)});
}

Elements elements_of(const Formula& formula) {
    const std::vector<Formula>& parts = formula.parts;
    const auto two = [&parts](std::string_view name) {
        return Elements{element(name, one(parts[0]) + one(parts[1]))};
    };
    switch (formula.kind) {
        case FormulaKind::Row:
            return row_elements(parts);
        case FormulaKind::Number:
            return number_elements(formula.text);
        case FormulaKind::Name: {
            // One letter is italic by itself.
            const bool is_word = std::ranges::count_if(formula.text, [](char byte) {
                                     return !expr::is_continuation_byte(byte);
                                 }) > 1;
            return {element("mi", escaped(formula.text), is_word ? "mathvariant=\"italic\"" : "")};
        }
        case FormulaKind::Function:
            return {element("mi", escaped(formula.text), "mathvariant=\"normal\"")};
        case FormulaKind::Operator:
            return {sign_element(formula.text)};
        case FormulaKind::Space:
            return {kThinSpace};
        case FormulaKind::Fraction:
            return two("mfrac");
        case FormulaKind::Power:
            return two("msup");
        case FormulaKind::Subscript:
            return two("msub");
        case FormulaKind::Root:
            return parts.size() == 1 ? Elements{element("msqrt", one(parts[0]))} : two("mroot");
        case FormulaKind::Choice: {
            if (formula.text == "P") {  // ₁₀P₃
                return {element("mmultiscripts", "<mi>P</mi>" + one(parts[1]) +
                                                     "<none/><mprescripts/>" + one(parts[0]) +
                                                     "<none/>")};
            }
            const std::string both =
                element("mfrac", one(parts[0]) + one(parts[1]), "linethickness=\"0\"");
            return {grouped({sign_element("("), both, sign_element(")")})};
        }
        case FormulaKind::Parentheses:
            return {fenced(parts[0], "(", ")")};
        case FormulaKind::Brackets:
            return {fenced(parts[0], "[", "]")};
        case FormulaKind::Absolute:
            return {fenced(parts[0], "|", "|")};
        case FormulaKind::Text:
            return {element("mtext", escaped(formula.text))};
        case FormulaKind::Integral: {
            const std::string sign =
                element("msubsup", sign_element("∫") + one(parts[0]) + one(parts[1]));
            Elements inside = elements_of(parts[2]);
            inside.push_back(kThinSpace);
            inside.push_back("<mi>d</mi>");
            inside.push_back(one(parts[3]));
            return {grouped({sign, grouped(inside)})};
        }
        case FormulaKind::System:
            return {system_element(parts, true)};
        case FormulaKind::Lines:
            return {lines_element(parts, true)};
        case FormulaKind::Matrix:
            return {grouped({sign_element("["), matrix_element(parts, std::stoul(formula.text)),
                             sign_element("]")})};
    }
    return {};  // not reached
}

}  // namespace

std::string latex(const Formula& formula) {
    const auto part = [&formula](std::size_t i) { return latex(formula.parts[i]); };
    switch (formula.kind) {
        case FormulaKind::Row:
            return row_as_latex(formula.parts);
        case FormulaKind::Number:
            return with_commands(formula.text);
        case FormulaKind::Name:
            return name_as_latex(formula.text);
        case FormulaKind::Function:
            return function_as_latex(formula.text);
        case FormulaKind::Operator:
            return " " + with_commands(formula.text) + " ";
        case FormulaKind::Space:
            return "\\,";
        case FormulaKind::Fraction:
            return "\\frac{" + part(0) + "}{" + part(1) + "}";
        case FormulaKind::Power:
            return as_base(formula.parts[0]) + "^{" + part(1) + "}";
        case FormulaKind::Subscript:
            return as_base(formula.parts[0]) + "_{" + part(1) + "}";
        case FormulaKind::Root:
            return formula.parts.size() == 1 ? "\\sqrt{" + part(0) + "}"
                                             : "\\sqrt[" + part(1) + "]{" + part(0) + "}";
        case FormulaKind::Choice:
            if (formula.text == "P") return "{}_{" + part(0) + "}P_{" + part(1) + "}";
            return "\\binom{" + part(0) + "}{" + part(1) + "}";
        case FormulaKind::Parentheses:
            return between_signs(formula.parts[0], "(", ")");
        case FormulaKind::Brackets:
            return between_signs(formula.parts[0], "[", "]");
        case FormulaKind::Absolute:
            return between_signs(formula.parts[0], "|", "|");
        case FormulaKind::Text:
            return "\\text{" + words_as_latex(formula.text) + "}";
        case FormulaKind::Integral:
            return "\\int_{" + part(0) + "}^{" + part(1) + "} " + part(2) + "\\,d" + part(3);
        case FormulaKind::System:
            return "\\begin{cases}" + joined(formula.parts, " \\\\ ") + "\\end{cases}";
        case FormulaKind::Lines:
            return "\\begin{aligned}" + joined(formula.parts, " \\\\ ", "& ") + "\\end{aligned}";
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

std::string mathml(const Formula& formula) {
    return element("math", all_of(elements_of(formula)),
                   "xmlns=\"http://www.w3.org/1998/Math/MathML\"");
}

}  // namespace calc::sheet
