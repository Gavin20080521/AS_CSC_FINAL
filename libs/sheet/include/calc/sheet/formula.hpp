#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

#include "calc/sheet/expression.hpp"

namespace calc::sheet {

enum class FormulaKind {
    Row,          // its parts, from left to right
    Number,       // digits and π: upright
    Name,         // a variable or a function of the sheet: italic
    Function,     // sin, Ans: upright
    Operator,     // + − · × =, with a little space on both sides
    Space,        // a thin space
    Fraction,     // two parts: above and below the line
    Power,        // two parts: the base, and what is raised
    Subscript,    // two parts: the name, and what is lowered
    Root,         // one part; or two, and the second is the 3 of a cube root
    Choice,       // two parts, the 10 and the 3 of nCr(10, 3): one above the other in parentheses,
                  // or for nPr with the text "P", lowered on both sides of a P
    Parentheses,  // one part, between ( and )
    Brackets,     // one part, between [ and ] (step 23)
    Absolute,     // one part, between | and |
    Text,         // words, as in "No solution": upright, in the font of the window (step 20)
    // ∫ with its ends below and above it, then what is integrated and the d of its x: four parts,
    // the lower end, the upper end, what is integrated, and the name of x (step 20)
    Integral,
    System,  // equations one below the other, with a brace in front of all of them (step 23)
    Lines,   // formulas one below the other, such as an equation and its solutions (step 24)
    // The numbers of a matrix, one row after the other, between [ and ] as high as all of it: the
    // text says how many columns it has (step 23)
    Matrix
};

// A formula the way a textbook sets it. The window draws it; here it is only a description.
struct Formula {
    FormulaKind kind = FormulaKind::Row;
    std::string text{};            // Number, Name, Function, Operator, Text; "C" or "P" of a Choice
    std::vector<Formula> parts{};  // the other kinds

    bool operator==(const Formula&) const = default;
};

Formula formula_of(const Expression& expression);
// The same with fractions such as 1/u on one row, for the top of a column of a table, which is not
// high enough for more.
Formula low_formula_of(const Expression& expression);

// A name: radius, v₀ for v0 and v_0, θ for theta.
Formula name_formula(std::string_view name);
// What asks about a random variable or says how it is distributed: P and N as a name is set, stdev
// and Geo as sin is.
Formula chance_formula(std::string_view name);

// A result, with at most 10 digits: 2.25, or 1.5 × 10^20 for 1.5e20.
Formula number_formula(double value);
// The same for digits as they are typed: 2.50 keeps its 0.
Formula digits_formula(std::string_view digits);

// Formulas one after the other.
Formula row(std::vector<Formula> parts);
Formula sign(std::string_view text);  // an Operator
Formula parentheses(Formula inside);
Formula brackets(Formula inside);
Formula matrix(std::vector<Formula> numbers, std::size_t columns);

// The formula for other programs (step 24): in LaTeX, "\frac{1}{2}x^{2}", and in MathML, "<math
// …>", which Word turns into an equation when it is pasted as text. Tests read the LaTeX.
std::string latex(const Formula& formula);
std::string mathml(const Formula& formula);

}  // namespace calc::sheet
