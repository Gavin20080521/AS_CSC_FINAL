#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace calc::session {

// One successful calculation: the expression as it was typed (without spaces or tabs at
// either end) and its result.
struct Entry {
    std::string input;
    double value = 0;

    bool operator==(const Entry&) const = default;  // exact comparison of the value
};

// Limits from docs/01-requirements.md, section 3.6.
inline constexpr std::size_t kMaxHistory = 100;          // beyond this, the oldest is dropped
inline constexpr std::uintmax_t kMaxFileSize = 1 << 20;  // 1 MiB; a larger file is damaged

// The text of a session file (decision D14 in docs/02-architecture.md), for example:
//
//   calc-session 1      format name and version
//   7<TAB>1+2*3         one line per entry: the exact result, a tab, the expression
//   9<TAB>(1+2)*3
//   end 2               the number of entries, so that a file that was cut short is noticed
//
// Every line ends with '\n'. Results are written by expr::format_exact, so reading them
// back gives exactly the same double.
std::string to_text(std::span<const Entry> entries);

// The result of checking the text of a session file.
struct Parsed {
    // If the text is valid: all its entries. If not: only the entry lines that passed
    // their own checks, in file order (":recover" keeps these).
    std::vector<Entry> entries;
    // The first problem found, such as "line 3: the result does not match the expression".
    // Nothing if the whole text is valid.
    std::optional<std::string> problem;
};

// Checks the text strictly: the first and the last line, the count, the line breaks, the
// number of entries, and that each expression, evaluated again, gives exactly the saved
// result. Any problem makes the whole text invalid.
Parsed parse_text(std::string_view text);

}  // namespace calc::session
