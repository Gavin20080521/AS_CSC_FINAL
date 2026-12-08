#include "calc/session/session_file.hpp"

#include <expected>
#include <format>
#include <utility>

#include "calc/expr/evaluator.hpp"
#include "calc/expr/number.hpp"
#include "calc/session/crc32.hpp"

namespace calc::session {
namespace {

constexpr std::string_view kHeader = "calc-session 2";
constexpr std::string_view kVersion1Header = "calc-session 1";
constexpr std::string_view kEntryType = "entry";

// The checksum of a line: the CRC-32 of the text before it, as 8 lowercase hex digits.
std::string checksum(std::string_view body) { return std::format("{:08x}", crc32(body)); }

// "<result><TAB><expression>": the fields of an entry in both versions. A result never
// contains a tab, so the first tab separates the two; the expression itself may contain
// tabs (rule R2).
std::expected<Entry, std::string> parse_entry_fields(std::string_view fields) {
    const std::size_t tab = fields.find('\t');
    if (tab == std::string_view::npos) {
        return std::unexpected("there is no tab between the result and the expression");
    }
    const std::optional<double> value = expr::parse_exact(fields.substr(0, tab));
    if (!value) return std::unexpected("the result is not a valid number");
    const std::string_view input = fields.substr(tab + 1);
    if (input.empty()) return std::unexpected("the expression is empty");
    return Entry{std::string(input), *value};
}

// Checks one line of version 2: "<type><TAB><fields><TAB><checksum>". The checksum is
// checked first: if it matches, the line is exactly as calc wrote it, so a damaged type or
// field shows up as a wrong checksum.
std::expected<Entry, std::string> parse_line(std::string_view line) {
    // The checksum has no tab, so the last tab comes right before it.
    const std::size_t last_tab = line.rfind('\t');
    if (last_tab == std::string_view::npos) return std::unexpected("there is no checksum");
    const std::string_view body = line.substr(0, last_tab);
    if (line.substr(last_tab + 1) != checksum(body)) {
        return std::unexpected("the checksum does not match");
    }

    const std::size_t tab = body.find('\t');  // the type ends at the first tab
    const std::string_view type = body.substr(0, tab);
    const std::string_view fields = tab == std::string_view::npos ? "" : body.substr(tab + 1);
    // New kinds of lines (modes, variables, functions) will be new types. Until this
    // program knows a type, a line of that type makes the file damaged: skipping it would
    // drop it from the file at the next save.
    if (type != kEntryType) return std::unexpected(std::format("unknown line type '{}'", type));
    return parse_entry_fields(fields);
}

// Checks one line of version 1: "<result><TAB><expression>", with no checksum. Instead, the
// expression is evaluated again. Version 1 files hold only + - * / and parentheses, whose
// results later versions of calc never change (docs/03-roadmap.md: the meaning of an input
// that works never changes), so this check stays valid.
std::expected<Entry, std::string> parse_version1_line(std::string_view line) {
    std::expected<Entry, std::string> entry = parse_entry_fields(line);
    if (!entry) return entry;
    const expr::Result<double> value = expr::evaluate_text(entry->input);
    if (!value) return std::unexpected("the expression is not valid: " + value.error().message);
    // Exact comparison on purpose: the file stores the exact result, so a difference even
    // in the last bit means that the line was changed.
    if (*value != entry->value) return std::unexpected("the result does not match the expression");
    return entry;
}

}  // namespace

std::string to_text(std::span<const Entry> entries) {
    std::string text{kHeader};
    text += '\n';
    for (const Entry& entry : entries) {
        const std::string body =
            std::format("{}\t{}\t{}", kEntryType, expr::format_exact(entry.value), entry.input);
        text += std::format("{}\t{}\n", body, checksum(body));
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
        note("the last line has no line break, so the file may have been cut short");
    }

    std::vector<std::string_view> lines;  // without their '\n'; never empty
    for (std::size_t start = 0;;) {
        const std::size_t end = text.find('\n', start);
        lines.push_back(text.substr(start, end - start));  // up to the end if there is no '\n'
        if (end == std::string_view::npos) break;
        start = end + 1;
    }

    // Version 1 is read by its own rules. Any other first line is a problem; the lines
    // after it are then checked as version 2, the format that calc writes now.
    const bool version1 = lines.front() == kVersion1Header;
    if (!version1 && lines.front() != kHeader) {
        note(std::format("line 1 is not '{}'", kHeader));
    }

    // The lines between the first line and the 'end' line.
    const bool has_end_line = lines.size() >= 2 && lines.back().starts_with("end");
    const std::size_t middle_lines = has_end_line ? lines.size() - 2 : lines.size() - 1;
    for (std::size_t i = 1; i <= middle_lines; ++i) {
        const std::size_t line_number = i + 1;
        if (lines[i].starts_with("end")) {
            note(std::format("line {}: 'end' must be the last line", line_number));
            continue;
        }
        std::expected<Entry, std::string> entry =
            version1 ? parse_version1_line(lines[i]) : parse_line(lines[i]);
        if (entry) {
            parsed.entries.push_back(std::move(*entry));
        } else {
            note(std::format("line {}: {}", line_number, entry.error()));
        }
    }
    if (parsed.entries.size() > kMaxHistory) {
        note(std::format("more than {} calculations", kMaxHistory));
    }

    // The count covers every line between the first and the last, whatever its type, so a
    // missing line is noticed even before this program knows what kind of line it was.
    if (!has_end_line) {
        note("the 'end' line is missing, so the file may have been cut short");
    } else if (const std::string expected = std::format("end {}", middle_lines);
               lines.back() != expected) {
        note(std::format("line {}: should be '{}', the number of lines between it and line 1",
                         lines.size(), expected));
    }
    return parsed;
}

}  // namespace calc::session
