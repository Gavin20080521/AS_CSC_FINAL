#include "decimal.hpp"

#include <cstdlib>
#include <string>

namespace calc::expr::detail {

double decimal_to_double(std::string_view text) {
    // std::strtod rounds to the nearest double. It reads the decimal point of the current
    // C locale, but this program never calls setlocale, so the locale stays "C" and the
    // decimal point is always '.'. std::from_chars would avoid the locale question, but
    // older standard libraries lack its floating-point version (docs/02-architecture.md D1).
    // strtod needs a null-terminated string, so copy the (at most 1000-byte) text first.
    const std::string copy(text);
    return std::strtod(copy.c_str(), nullptr);
}

}  // namespace calc::expr::detail
