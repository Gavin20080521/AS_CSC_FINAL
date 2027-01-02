#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "calc/sheet/formula.hpp"
#include "calc/sheet/reader.hpp"

namespace calc::sheet {

// A line as it is typed and seen (docs/07-mac-app.md, section 3, step 21): rows of signs, with
// fractions, powers and roots in them, set as in a textbook. A line that is not finished, or wrong,
// has one too. formula.hpp is for what is calculated: results and derivatives.

enum class TypedKind {
    Digit,         // of a number: 2, the point of 2.5, the e of 2e5
    Letter,        // a name of one letter: x, θ, π
    Word,          // one letter of a longer name: radius
    Upright,       // one letter of the name of a function, or of Ans
    Lowered,       // of a name: the 0 of v0
    Differential,  // the d of dx
    Operator,      // + − · between two things
    Sign,          // the − of −2
    Relation,      // = < ≤ > ≥, also those of P(85 < X < 115)
    Comma,         // not between parentheses: before the range of an equation
    NextRow,  // the comma between two equations of a system: what is behind it is one row lower
    Dots,     // the … of [1, …, 10]
    Mark,     // the ′ of f′(x), ° and !
    Wrong,    // a sign without a meaning where it is, such as a ) without a (
    // With rows inside
    Fraction,     // above the line, below it
    Power,        // the exponent. Its base is what comes before it
    Root,         // what is under it; and the 3 of root(8, 3)
    Choice,       // the 10 and the 3 of 10 nCr 3, which are one above the other in parentheses, or
                  // of 10 nPr 3, which are lowered on both sides of a P
    Parentheses,  // one row for each part between commas
    Brackets,     // the same between [ and ]
    Matrix,    // [2, 1; 1, -1]: one row for each of its boxes, from left to right, and then those
               // below them
    Bars,      // |x|
    Integral,  // the lower end, the upper end, what is integrated
    Caret      // the cursor, while the editor changes a line (editor.cpp)
};

struct TypedRow;

struct TypedItem {
    TypedKind kind = TypedKind::Digit;
    // What is seen: "x", "−", "π". Root: "3" for a cube root. Choice: "C" or "P". Integral: the x
    // of its dx, or "" if the dx is typed. Matrix: how many boxes are beside each other, "2".
    std::string text{};
    // How it is typed: "x", "-", "pi"; for a Root "√" or "sqrt"; for a Choice "nCr", or "nCr(" as
    // long as there is a ( but no ).
    std::string typed{};
    bool space = false;  // whether the user has typed a space before it
    // It begins a name that was typed with one key, such as the sin of the app's keypad. So it
    // never goes on with a name or a number before it, also without a space: a sin(x) is not
    // asin(x).
    bool whole = false;
    bool joined = false;  // it goes on with the name or the number of the item before it
    // Nothing in the text says where it ends. Parentheses, Brackets, Matrix and Bars: the ) is not
    // typed yet, so it is gray. Fraction, Power, Root and Choice: there are no parentheses, as in
    // 1/2, so what is typed next can still belong to it.
    bool open = false;
    // Nobody typed it: a · that keeps two numbers apart, as in x²·3 for a 3 typed after x².
    bool added = false;
    // It was typed right behind a denominator, an exponent, a root or the k of n nCr k, without a
    // space, and is not part of it: the a of x^ra. With more letters it can still become part of
    // it, as in x^radius.
    bool right_behind = false;
    std::vector<TypedRow> rows{};
    std::size_t from = 0;  // where it is in the text, in bytes: from `from` up to `to`
    std::size_t to = 0;
};

struct TypedRow {
    std::vector<TypedItem> items{};
    // The line goes on from the result above it, as *2 does: a gray Ans is before the first item.
    bool after_result = false;
    std::size_t from = 0;
    std::size_t to = 0;
};

// What nobody typed in a text, by where it is, in bytes.
struct AddedSigns {
    std::vector<std::size_t> closing{};  // ) and ] which are gray
    std::vector<std::size_t> dots{};     // *
    std::vector<std::size_t> spaces{};
    std::vector<std::size_t> spaces_right_behind{};  // those before a TypedItem::right_behind
    // ( of those around a denominator, an exponent, a root or a fraction, and of the nCr(10,3) for
    // 10 nCr 3
    std::vector<std::size_t> around{};
    std::vector<std::size_t> wholes{};  // where the names begin that are TypedItem::whole
};

// The rows of an item from left to right, as the cursor goes through them: the k-th one. The 3 of
// root(8, 3) comes first.
std::size_t row_in_order(const TypedItem& item, std::size_t k);

// How a text is seen. It never fails. The fractions, exponents and roots are those that
// read_expression() calculates with, for the same names and parameter. `line` says whether the text
// is a whole line, which can go on from the result above, or only a part of one. A text of more
// than 2000 bytes, which cannot be calculated either, is only signs one after the other.
TypedRow read_typed(std::string_view text, const Names& names = {},
                    std::string_view parameter = "x", bool line = true,
                    const AddedSigns& added = {});

// The text of a row, which reads back as the same row: "(x+1)/(2a)", and "nCr(10,3)" for 10 nCr 3.
// It has parentheses wherever another program could read it differently without them.
struct TypedText {
    std::string text{};
    AddedSigns added{};
    std::size_t caret = 0;  // where the Caret is; the end of the text if there is none
};
TypedText write_typed(const TypedRow& row);

// The same without the spaces that keep names apart, as in "2pi r". So the letters p and i that
// have come next to each other are read as pi.
TypedText write_letters_together(const TypedRow& row);

// The text of what is before the Caret, for typing on: 1/2a and not 1/(2a), so that the next sign
// goes where it goes if a line is typed from its start. The Caret must be at the end of the
// denominators, exponents and roots that it is in. `as_typed` says that what was typed right behind
// one of them has no space before it, so that x^ra can become x^radius; the text can mean something
// else then if the line was changed since.
TypedText write_before_caret(const TypedRow& row, bool as_typed = false);

// Makes a row that was put together from parts one that can be written: adds the · that two numbers
// need between them, takes away those that are not needed any more, puts (1/2)² in parentheses, and
// makes a gray ) black that has something behind it.
void tidy(TypedRow& row);

// Whether two rows look the same, apart from which letters make up a name and from gray signs.
bool look_same(const TypedRow& one, const TypedRow& other);

// The line as it is seen, as a formula that other programs can have (step 24). Nothing if something
// is missing in it, or has no meaning where it is.
std::optional<Formula> formula_of(const TypedRow& line);

}  // namespace calc::sheet
