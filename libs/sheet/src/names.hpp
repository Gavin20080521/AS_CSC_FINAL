#pragma once

#include <string_view>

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

}  // namespace calc::sheet
