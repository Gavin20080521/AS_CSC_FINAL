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

}  // namespace calc::expr
