#pragma once

#include <cstddef>
#include <span>
#include <vector>

#include "calc/sheet/typed.hpp"

namespace calc::sheet {

// What typed.cpp, typed_text.cpp and editor.cpp have to know about the items of a row.

inline bool is_caret(const TypedItem& item) { return item.kind == TypedKind::Caret; }

// A digit, or the point or the e of a number.
inline bool is_digit(const TypedItem& item) { return item.kind == TypedKind::Digit; }

// A letter or a digit of a name.
bool is_in_name(const TypedItem& item);

// (x+1), [3, 5], a matrix or |x|.
bool is_group(const TypedItem& item);

// How many boxes of a Matrix are beside each other, and how many are one below the other.
std::size_t columns_of(const TypedItem& matrix);
std::size_t lines_of(const TypedItem& matrix);

// Makes a Matrix of the brackets `group`, with these boxes in its lines. Those that a line has too
// few are added, empty.
void make_matrix(TypedItem& group, std::vector<std::vector<TypedRow>> lines);

// A denominator, an exponent, a root or the k of n nCr k that nobody has closed with a ).
bool is_open_part(const TypedItem& item);

// Whether this is nCr(10, 3 without its ), which is not left before that is typed.
bool is_open_call(const TypedItem& item);

// Not one of the signs that are between two things, or in front of one, such as + and =.
bool is_operand(const TypedItem& item);

// Whether a row can be multiplied without parentheses around it: 2x and sin(x), but not x+1, not −x
// and not (x), which has them.
bool is_one_term(const TypedRow& row);

// Whether a row is just a number, or just a name such as x or v0.
enum class Single { No, Number, Name };
Single single(const TypedRow& row);

// Whether the items end with the name of a function that is not one of the sheet, with or without
// an exponent: sin or sin². Ans is upright too, but it is a number.
bool ends_with_builtin(std::span<const TypedItem> items);

}  // namespace calc::sheet
