#pragma once

#include <cstddef>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "calc/expr/builtins.hpp"
#include "calc/sheet/reader.hpp"
#include "calc/sheet/special.hpp"

namespace calc::sheet {

// The tokens of an expression, once it is clear what each word means and how far each denominator,
// exponent and root goes. The reader (reader.cpp) calculates with them.

enum class Meaning {
    Unknown,
    Variable,
    Parameter,
    Constant,  // pi and e
    Ans,
    Builtin,       // sqrt, sin
    Function,      // f, which a line of the sheet defines, or the y of y'
    Integral,      // the word int
    Differential,  // d, and then x: the dx of ∫(x^2 dx, 0, 1)
    // Step 23
    Special,       // normalcdf, the nCr of nCr(10, 3), and the E of E(X)
    Choice,        // the nCr of 10 nCr 3, or the C of 10C3
    Probability,   // the P of P(X < 3)
    Random,        // its X, or a small x that means X
    Distribution,  // the N of X ~ N(0, 1)
    Imaginary      // the i of 3 + 4i
};

struct Symbol {
    // A word that is several names written together, such as ax, has become one token for each
    // name.
    Token token{};
    Meaning meaning = Meaning::Unknown;          // of a Word
    const expr::BuiltinInfo* builtin = nullptr;  // Constant, Ans and Builtin
    const SpecialFunction* special = nullptr;    // Special and Choice
    std::string random{};                        // Random: "X", also for a small x
    std::size_t source = 0;                      // the token that it is, or a part of
    // Of a / or ^, of a √, of a Choice, and of a function without parentheses such as the sin of
    // sin 2x: the symbol after the last one that belongs to it, as the + of x/2a+3.
    std::size_t end = 0;
    // Of a [: whether it starts the next row of a matrix without a comma before it, as the second
    // one in [[2, 1][1, -1]], which is how a TI-84 writes it.
    bool next_row = false;

    bool is_differential() const {
        return token.kind == TokenKind::Word && meaning == Meaning::Differential;
    }
};

// The symbols of `tokens`, which end with End. What is typed right after a denominator, an exponent
// or a root, without a space, belongs to it as in a textbook (docs/07-mac-app.md, section 3, step
// 21):
// - 1/2x is (1/2)x, because a fraction of two numbers is a coefficient, but (x+1)/2a is over 2a. A
//   ( or a function belongs to a denominator only after a letter: x/2(a+b) is (x/2)(a+b), and
//   1/x(x+1) is over x(x+1).
// - e^2x, 2^3x and (1+r)^2t have the letters in the exponent, but x^2y is x^2 times y, and so is
//   3*10^8t. A ( or a function is never in an exponent.
// - √2x is the root of 2x: all up to the next function, as for sin 2x.
// - (x+1) as all of a denominator, an exponent or a root says itself how far it goes.
// - 10 nCr 3 is one number in a denominator or a root, but not in an exponent.
std::vector<Symbol> symbols_of(std::span<const Token> tokens, const Names& names,
                               std::string_view parameter);

// Whether a number behind this symbol multiplies what it ends: (1+2)3, 3!2 and 4/3 pi 6^3, but not
// x 2, which can also be a ^ that was forgotten.
bool ends_before_number(const Symbol& symbol);

// Whether the symbol `i` is the T of A^T, if T has no value: if A is a matrix, that is the
// transposed one. In an equation such as A^T B = B, a T without a value was taken for the unknown.
bool is_transposing(std::span<const Symbol> symbols, std::size_t i);

// Whether the symbol `i` is the [ of L[2], and not that of 2[a + b] or L [2]: whether there is a
// name or something in parentheses before it, without a space. Not for the next row of a matrix,
// and not for the [ of a matrix: a[2, 1; 1, -1] is a product.
bool can_be_index(std::span<const Symbol> symbols, std::size_t i);

// Whether a function is drawn as a sign, and not with its name: √, ∛, a root and |x|.
bool is_drawn_as_sign(const expr::BuiltinInfo& function);

}  // namespace calc::sheet
