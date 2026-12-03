#pragma once

#include <optional>
#include <string>
#include <string_view>

namespace calc::expr {

// Text for the user: at most 10 significant digits. Uses scientific notation when the
// exponent is below -4 or at least 10, written like 1.5e20 or 1e-5. -0 is shown as 0.
std::string format_for_display(double value);

// Exact text for the session file: the shortest decimal that converts back to exactly
// the same double. -0 is written as 0.
std::string format_exact(double value);

// Reads text written by format_exact: an optional '-' and then a number in the syntax of
// rules R3 and R4, with nothing before or after it. Returns nothing if the text is not
// exactly that, or if its value is not finite.
std::optional<double> parse_exact(std::string_view text);

}  // namespace calc::expr
