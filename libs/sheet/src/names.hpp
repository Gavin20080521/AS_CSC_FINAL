#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace calc::sheet {

// How a name is set: v₀ for v0, v with a small max below for v_max, and θ for theta.
struct NameParts {
    std::string_view main{};     // "v", "theta"
    std::string_view lowered{};  // "0", "max", or "" if nothing is lowered
    std::string_view greek{};  // "θ" for theta, or "" for the names that are set as they are typed
};
NameParts parts_of_name(std::string_view name);

// The word for a Greek letter, "theta" for θ, or "".
std::string_view greek_word(std::string_view letter);

// The name as plain text for the user: "θ1" for theta1, and "v0" for v0.
std::string shown_name(std::string_view name);

// Whether two names are the same but for upper and lower case, as invNorm and invnorm are.
bool is_same_in_any_case(std::string_view one, std::string_view other);

// The y of y' or ∫(y, 0, 1) is the curve of another line, such as y = x^2. Inside, it is a function
// like f: "y@" as read_expression() reads it, and "y@3" when the sheet has found that it is the
// curve of line 3. So y' is "y@3'" there. Nobody can type such a name.
inline constexpr std::string_view kCurveOfY = "y@";
std::string curve_of_y(std::size_t line);
bool is_curve_of_y(std::string_view name);

// The name inside for a column of a table that has only a formula such as t^2 at its top: "@2" for
// column 2. Nobody can type it either.
std::string nameless_column(std::size_t column);
bool is_nameless_column(std::string_view name);

// The name of a function, maybe with ' after it, for the user: "y'" for "y@3'", and "f'" for f'.
std::string shown_function(std::string_view name);

// The T of A^T, the transposed matrix, if nothing on the sheet is called T.
inline constexpr std::string_view kTransposed = "T";

// Texts in a sentence: "a", "a and b" or "a, b and c".
std::string listed(const std::vector<std::string>& texts, std::string_view last = "and");

}  // namespace calc::sheet
