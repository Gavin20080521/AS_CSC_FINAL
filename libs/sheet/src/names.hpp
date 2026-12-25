#pragma once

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

// Texts in a sentence: "a", "a and b" or "a, b and c".
std::string listed(const std::vector<std::string>& texts);

}  // namespace calc::sheet
