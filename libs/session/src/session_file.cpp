#include "calc/session/session_file.hpp"

#include <expected>
#include <format>
#include <utility>

#include "calc/expr/evaluator.hpp"
#include "calc/expr/number.hpp"

namespace calc::session {
namespace {

constexpr std::string_view kHeader = "calc-session 1";

// Checks one entry line: "<result><TAB><expression>". A result never contains a tab, so
// the first tab separates the two parts; the expression itself may contain tabs (rule R2).
std::expected<Entry, std::string> parse_entry(std::string_view line) {
    const std::size_t tab = line.find('\t');
    if (tab == std::string_view::npos) {
        return std::unexpected("there is no tab between the result and the expression");
    }
    const std::optional<double> saved = expr::parse_exact(line.substr(0, tab));
    if (!saved) return std::unexpected("the result is not a valid number");

    const std::string_view input = line.substr(tab + 1);
    const expr::Result<double> value = expr::evaluate_text(input);
    if (!value) return std::unexpected("the expression is not valid: " + value.error().message);
    // Exact comparison on purpose: the file stores the exact result, so a difference even
    // in the last bit means that the line was changed.
    if (*value != *saved) return std::unexpected("the result does not match the expression");
    return Entry{std::string(input), *saved};
}

}  // namespace

std::string to_text(std::span<const Entry> entries) {
    std::string text{kHeader};
    text += '\n';
    for (const Entry& entry : entries) {
        text += expr::format_exact(entry.value);
        text += '\t';
        text += entry.input;
        text += '\n';
    }
    text += std::format("end {}\n", entries.size());
    return text;
}

Parsed parse_text(std::string_view text) {
    Parsed parsed;
    // Keep only the first problem, but go on checking: :recover needs every good entry.
    const auto note = [&parsed](std::string problem) {
        if (!parsed.problem) parsed.problem = std::move(problem);
    };

    if (text.empty()) {
        note("the file is empty");
        return parsed;
    }
    if (text.back() == '\n') {
        text.remove_suffix(1);
    } else {
        note("the last line has no line break (the file may have been cut short)");
    }

    std::vector<std::string_view> lines;  // without their '\n'; never empty
    for (std::size_t start = 0;;) {
        const std::size_t end = text.find('\n', start);
        lines.push_back(text.substr(start, end - start));  // up to the end if there is no '\n'
        if (end == std::string_view::npos) break;
        start = end + 1;
    }

    if (lines.front() != kHeader) note("line 1 is not 'calc-session 1'");

    // The entries are the lines between the first line and the 'end' line.
    const bool has_end_line = lines.size() >= 2 && lines.back().starts_with("end");
    const std::size_t entry_lines = has_end_line ? lines.size() - 2 : lines.size() - 1;
    for (std::size_t i = 1; i <= entry_lines; ++i) {
        const std::size_t line_number = i + 1;
        if (lines[i].starts_with("end")) {
            note(std::format("line {}: 'end' must be the last line", line_number));
            continue;
        }
        std::expected<Entry, std::string> entry = parse_entry(lines[i]);
        if (entry) {
            parsed.entries.push_back(std::move(*entry));
        } else {
            note(std::format("line {}: {}", line_number, entry.error()));
        }
    }
    if (entry_lines > kMaxHistory) note(std::format("more than {} calculations", kMaxHistory));

    if (!has_end_line) {
        note("the 'end' line is missing (the file may have been cut short)");
    } else if (const std::string expected = std::format("end {}", entry_lines);
               lines.back() != expected) {
        note(std::format("line {}: should be '{}', the number of calculations above it",
                         lines.size(), expected));
    }
    return parsed;
}

}  // namespace calc::session
