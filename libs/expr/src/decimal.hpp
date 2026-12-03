#pragma once

#include <string_view>

// Private helpers shared by lexer.cpp and number.cpp. Not part of the public interface.
namespace calc::expr::detail {

inline bool is_digit(char c) { return c >= '0' && c <= '9'; }

// Converts decimal text that has already been checked against the number syntax
// (an optional '-' and rules R3-R4) to the nearest double. The result may be infinite
// or subnormal; callers decide what to accept.
double decimal_to_double(std::string_view text);

}  // namespace calc::expr::detail
