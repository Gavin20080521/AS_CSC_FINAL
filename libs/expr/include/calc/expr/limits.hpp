#pragma once

#include <cstddef>

namespace calc::expr {

// Limits from docs/01-requirements.md, section 3.6.

// Bytes in one line of input.
inline constexpr std::size_t kMaxInputLength = 1000;

// Levels of parentheses and unary minus signs. Parsing, evaluating and destroying the
// syntax tree are all recursive, so unlimited nesting could overflow the stack.
inline constexpr std::size_t kMaxNestingDepth = 64;

// Binary and unary operators in one expression. A long chain such as 1+1+...+1 needs no
// parentheses but still builds a deep tree; this limit also bounds that depth.
inline constexpr std::size_t kMaxOperators = 256;

// Functions that a calculation uses (step 15), counting each one every time it is used. With
// Y2=Y1(x)+Y1(x), Y3=Y2(x)+Y2(x) and so on, each function doubles the work, or with more
// terms multiplies it by up to 257, so without a limit a short line could run for years.
inline constexpr std::size_t kMaxFunctionCalls = 10000;

// Levels of the syntax trees that are being evaluated at the same moment. The limits above
// keep one line within about 320, but a line can use a function that uses another one, and
// evaluating is recursive: ten functions inside each other could overflow the stack.
inline constexpr std::size_t kMaxEvaluationDepth = 1000;

}  // namespace calc::expr
