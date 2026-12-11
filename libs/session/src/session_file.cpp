#include "calc/session/session_file.hpp"

#include <expected>
#include <format>
#include <optional>
#include <string>
#include <utility>

#include "calc/expr/evaluator.hpp"
#include "calc/expr/number.hpp"
#include "calc/expr/variables.hpp"
#include "calc/session/crc32.hpp"

namespace calc::session {
namespace {

constexpr std::string_view kHeader = "calc-session 2";
constexpr std::string_view kVersion1Header = "calc-session 1";
constexpr std::string_view kEntryType = "entry";
constexpr std::string_view kModeType = "mode";
constexpr std::string_view kVariableType = "var";
constexpr std::string_view kAngleSetting = "angle";  // the setting that a mode line sets

// What one line between the first and the last holds: an entry, the angle mode, or a
// variable and its value.
struct Line {
    std::optional<Entry> entry{};
    std::optional<expr::AngleMode> angle_mode{};
    std::optional<std::pair<char, double>> variable{};
};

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

// "angle<TAB>deg" or "angle<TAB>rad": the fields of a mode line. The angle mode is the only
// setting so far; step 10 of docs/05-development-plan.md adds others.
std::expected<expr::AngleMode, std::string> parse_mode_fields(std::string_view fields) {
    const std::size_t tab = fields.find('\t');
    const std::string_view setting = fields.substr(0, tab);
    const std::string_view value = tab == std::string_view::npos ? "" : fields.substr(tab + 1);
    if (setting != kAngleSetting) return std::unexpected(std::format("unknown mode '{}'", setting));
    if (value == "rad") return expr::AngleMode::Radians;
    if (value == "deg") return expr::AngleMode::Degrees;
    return std::unexpected(std::format("unknown angle mode '{}'", value));
}

// "A<TAB>7": the fields of a var line, a variable's letter and its exact value.
std::expected<std::pair<char, double>, std::string> parse_variable_fields(std::string_view fields) {
    const std::size_t tab = fields.find('\t');
    if (tab == std::string_view::npos) {
        return std::unexpected("there is no tab between the variable and its value");
    }
    const std::string_view name = fields.substr(0, tab);
    if (!expr::is_variable_name(name)) {
        return std::unexpected(std::format("'{}' cannot be a variable", name));
    }
    const std::optional<double> value = expr::parse_exact(fields.substr(tab + 1));
    if (!value) return std::unexpected("the value is not a valid number");
    return std::pair{name.front(), *value};
}

// Checks one line of version 2: "<type><TAB><fields><TAB><checksum>". The checksum is
// checked first: if it matches, the line is exactly as calc wrote it, so a damaged type or
// field shows up as a wrong checksum.
std::expected<Line, std::string> parse_line(std::string_view line) {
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
    if (type == kEntryType) {
        std::expected<Entry, std::string> entry = parse_entry_fields(fields);
        if (!entry) return std::unexpected(entry.error());
        return Line{.entry = std::move(*entry)};
    }
    if (type == kModeType) {
        const std::expected<expr::AngleMode, std::string> mode = parse_mode_fields(fields);
        if (!mode) return std::unexpected(mode.error());
        return Line{.angle_mode = *mode};
    }
    if (type == kVariableType) {
        std::expected<std::pair<char, double>, std::string> variable =
            parse_variable_fields(fields);
        if (!variable) return std::unexpected(variable.error());
        return Line{.variable = *variable};
    }
    // New kinds of lines (functions, other modes) will be new types. Until this program
    // knows a type, a line of that type makes the file damaged: skipping it would drop it
    // from the file at the next save.
    return std::unexpected(std::format("unknown line type '{}'", type));
}

// Checks one line of version 1: "<result><TAB><expression>", with no checksum. Instead, the
// expression is evaluated again. Version 1 files hold only + - * / and parentheses, whose
// results later versions of calc never change (docs/03-roadmap.md: the meaning of an input
// that works never changes), so this check stays valid. They do not depend on the angle
// mode, Ans or variables either: version 1 files have no trigonometric functions, no Ans and
// no variables, so a new session's Context{} will do. No Ans is added in front either (S7):
// calc never saved a line that starts with an operator before Ans existed. Nor did it store
// anything, so a line with -> cannot be from a version 1 file.
std::expected<Line, std::string> parse_version1_line(std::string_view line) {
    std::expected<Entry, std::string> entry = parse_entry_fields(line);
    if (!entry) return std::unexpected(entry.error());
    const expr::Result<expr::LineValue> calculated =
        expr::evaluate_line(entry->input, expr::Context{});
    if (!calculated) {
        return std::unexpected("the expression is not valid: " + calculated.error().message);
    }
    if (calculated->store_into) return std::unexpected("a version 1 file cannot store a value");
    // Exact comparison on purpose: the file stores the exact result, so a difference even
    // in the last bit means that the line was changed.
    if (calculated->value != entry->value) {
        return std::unexpected("the result does not match the expression");
    }
    return Line{.entry = std::move(*entry)};
}

}  // namespace

std::string to_text(std::span<const Entry> entries, expr::AngleMode angle_mode,
                    const expr::Variables& variables) {
    std::string text{kHeader};
    text += '\n';
    std::size_t count = 0;  // the lines between the first line and the 'end' line
    const auto add_line = [&text, &count](const std::string& body) {
        text += std::format("{}\t{}\n", body, checksum(body));
        ++count;
    };
    if (angle_mode == expr::AngleMode::Degrees) {  // radians, the default, is left out
        add_line(std::format("{}\t{}\tdeg", kModeType, kAngleSetting));
    }
    for (const auto& [name, value] : variables) {  // A to Z, then a to z
        add_line(std::format("{}\t{}\t{}", kVariableType, name, expr::format_exact(value)));
    }
    for (const Entry& entry : entries) {
        add_line(
            std::format("{}\t{}\t{}", kEntryType, expr::format_exact(entry.value), entry.input));
    }
    text += std::format("end {}\n", count);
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
    bool has_angle_mode = false;  // a mode line has passed its checks
    for (std::size_t i = 1; i <= middle_lines; ++i) {
        const std::size_t line_number = i + 1;
        if (lines[i].starts_with("end")) {
            note(std::format("line {}: 'end' must be the last line", line_number));
            continue;
        }
        std::expected<Line, std::string> line =
            version1 ? parse_version1_line(lines[i]) : parse_line(lines[i]);
        if (!line) {
            note(std::format("line {}: {}", line_number, line.error()));
        } else if (line->entry) {
            parsed.entries.push_back(std::move(*line->entry));
        } else if (line->variable) {
            const auto [name, value] = *line->variable;
            if (parsed.variables.contains(name)) {  // keep the first one, for :recover
                note(std::format("line {}: the variable {} is given twice", line_number, name));
            } else {
                parsed.variables[name] = value;
            }
        } else if (has_angle_mode) {  // two different modes, or the same one twice
            note(std::format("line {}: the angle mode is given twice", line_number));
        } else {
            parsed.angle_mode = *line->angle_mode;
            has_angle_mode = true;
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
