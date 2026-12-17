#include "calc/session/session_file.hpp"

#include <array>
#include <expected>
#include <format>
#include <optional>
#include <string>
#include <utility>

#include "calc/expr/display.hpp"
#include "calc/expr/evaluator.hpp"
#include "calc/expr/functions.hpp"
#include "calc/expr/number.hpp"
#include "calc/expr/variables.hpp"
#include "calc/session/crc32.hpp"

namespace calc::session {
namespace {

constexpr std::string_view kHeader = "calc-session 2";
constexpr std::string_view kVersion1Header = "calc-session 1";
constexpr std::string_view kEntryType = "entry";
constexpr std::string_view kModeType = "mode";
constexpr std::string_view kWindowType = "window";
constexpr std::string_view kVariableType = "var";
constexpr std::string_view kFunctionType = "func";
// The settings that a mode line can set, and their names in the file.
enum class Setting { Angle, Notation, Decimals };
constexpr std::string_view kAngleSetting = "angle";        // rad or deg
constexpr std::string_view kNotationSetting = "notation";  // normal, sci or eng (step 10)
constexpr std::string_view kDecimalsSetting = "decimals";  // float, or 0 to 9 for FIX n

// What one mode line sets: one setting, and its value in the matching field.
struct ModeLine {
    Setting setting = Setting::Angle;
    expr::AngleMode angle_mode = expr::AngleMode::Radians;
    expr::Notation notation = expr::Notation::Normal;
    std::optional<int> fix{};  // for Setting::Decimals: FIX n, or empty for FLOAT
};

// What one line between the first and the last holds: an entry, a mode setting, the window, a
// variable and its value, or a function and its digit.
struct Line {
    std::optional<Entry> entry{};
    std::optional<ModeLine> mode{};
    std::optional<graph::Window> window{};
    std::optional<std::pair<char, double>> variable{};
    std::optional<std::pair<char, expr::Function>> function{};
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

// The fields of a mode line: a setting and its value, such as "angle<TAB>deg",
// "notation<TAB>sci" or "decimals<TAB>2". calc writes a line only for a value that is not the
// default (rad, normal, float), but it reads the defaults too.
std::expected<ModeLine, std::string> parse_mode_fields(std::string_view fields) {
    const std::size_t tab = fields.find('\t');
    const std::string_view setting = fields.substr(0, tab);
    const std::string_view value = tab == std::string_view::npos ? "" : fields.substr(tab + 1);
    if (setting == kAngleSetting) {
        if (value == "rad") return ModeLine{.angle_mode = expr::AngleMode::Radians};
        if (value == "deg") return ModeLine{.angle_mode = expr::AngleMode::Degrees};
        return std::unexpected(std::format("unknown angle mode '{}'", value));
    }
    if (setting == kNotationSetting) {
        ModeLine line{.setting = Setting::Notation};
        if (value == "normal") {
            line.notation = expr::Notation::Normal;
        } else if (value == "sci") {
            line.notation = expr::Notation::Scientific;
        } else if (value == "eng") {
            line.notation = expr::Notation::Engineering;
        } else {
            return std::unexpected(std::format("unknown notation '{}'", value));
        }
        return line;
    }
    if (setting == kDecimalsSetting) {
        if (value == "float") return ModeLine{.setting = Setting::Decimals};
        // One digit, 0 to 9: FIX 0 to FIX 9.
        if (value.size() == 1 && value[0] >= '0' && value[0] - '0' <= expr::kMaxFix) {
            return ModeLine{.setting = Setting::Decimals, .fix = value[0] - '0'};
        }
        return std::unexpected(std::format("unknown number of decimals '{}'", value));
    }
    return std::unexpected(std::format("unknown mode '{}'", setting));
}

// Sets the mode that `line` gives in `parsed`.
void use_mode_line(const ModeLine& line, Parsed& parsed) {
    switch (line.setting) {
        case Setting::Angle:
            parsed.angle_mode = line.angle_mode;
            break;
        case Setting::Notation:
            parsed.display_mode.notation = line.notation;
            break;
        case Setting::Decimals:
            parsed.display_mode.fix = line.fix;
            break;
    }
}

// "the angle mode", "the notation", "the number of decimals": a setting in a message.
std::string_view setting_name(Setting setting) {
    switch (setting) {
        case Setting::Angle:
            return "the angle mode";
        case Setting::Notation:
            return "the notation";
        case Setting::Decimals:
            break;
    }
    return "the number of decimals";
}

// "-5<TAB>5<TAB>-3<TAB>3": the fields of a window line: x from and to, then y from and to.
std::expected<graph::Window, std::string> parse_window_fields(std::string_view fields) {
    std::array<double, 4> numbers{};
    for (std::size_t i = 0; i < numbers.size(); ++i) {
        const std::size_t tab = fields.find('\t');
        const bool is_last = i + 1 == numbers.size();
        if ((tab == std::string_view::npos) != is_last) {
            return std::unexpected("a window must have four numbers");
        }
        const std::optional<double> number = expr::parse_exact(fields.substr(0, tab));
        if (!number) return std::unexpected("a number of the window is not valid");
        numbers[i] = *number;
        if (!is_last) fields.remove_prefix(tab + 1);
    }
    const graph::Window window{numbers[0], numbers[1], numbers[2], numbers[3]};
    if (const auto problem = graph::window_problem(window)) {
        return std::unexpected("the window is not valid: " + *problem);
    }
    return window;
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

// "1<TAB>x^2-2": the fields of a func line, the digit of a function's name and its text. As
// after the = of a definition, the text must be one that calc accepts (S11).
std::expected<std::pair<char, expr::Function>, std::string> parse_function_fields(
    std::string_view fields) {
    const std::size_t tab = fields.find('\t');
    if (tab == std::string_view::npos) {
        return std::unexpected("there is no tab between the function and its text");
    }
    const std::string_view digit = fields.substr(0, tab);
    if (digit.size() != 1 || digit[0] < '0' || digit[0] > '9') {
        return std::unexpected(std::format("'{}' is not the number of a function", digit));
    }
    expr::Result<expr::Function> function = expr::make_function(fields.substr(tab + 1));
    if (!function) {
        return std::unexpected("the function is not valid: " + function.error().message);
    }
    return std::pair{digit[0], std::move(*function)};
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
        const std::expected<ModeLine, std::string> mode = parse_mode_fields(fields);
        if (!mode) return std::unexpected(mode.error());
        return Line{.mode = *mode};
    }
    if (type == kWindowType) {
        const std::expected<graph::Window, std::string> window = parse_window_fields(fields);
        if (!window) return std::unexpected(window.error());
        return Line{.window = *window};
    }
    if (type == kVariableType) {
        std::expected<std::pair<char, double>, std::string> variable =
            parse_variable_fields(fields);
        if (!variable) return std::unexpected(variable.error());
        return Line{.variable = *variable};
    }
    if (type == kFunctionType) {
        std::expected<std::pair<char, expr::Function>, std::string> function =
            parse_function_fields(fields);
        if (!function) return std::unexpected(function.error());
        return Line{.function = std::move(*function)};
    }
    // New kinds of lines (such as other modes) will be new types. Until this
    // program knows a type, a line of that type makes the file damaged: skipping it would drop
    // it from the file at the next save.
    return std::unexpected(std::format("unknown line type '{}'", type));
}

// Checks one line of version 1: "<result><TAB><expression>", with no checksum. Instead, the
// expression is evaluated again. Version 1 files hold only + - * / and parentheses, whose
// results later versions of calc never change (docs/03-roadmap.md: the meaning of an input
// that works never changes), so this check stays valid. They do not depend on the angle
// mode, Ans, variables or functions either: version 1 files have no trigonometric functions and
// none of the others, so a new session's Context{} will do. No Ans is added in front either (S7):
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
                    expr::DisplayMode display_mode, const graph::Window& window,
                    const expr::Variables& variables, const expr::Functions& functions) {
    std::string text{kHeader};
    text += '\n';
    std::size_t count = 0;  // the lines between the first line and the 'end' line
    const auto add_line = [&text, &count](const std::string& body) {
        text += std::format("{}\t{}\n", body, checksum(body));
        ++count;
    };
    // The defaults (radians, NORMAL, FLOAT, the standard window) are left out.
    if (angle_mode == expr::AngleMode::Degrees) {
        add_line(std::format("{}\t{}\tdeg", kModeType, kAngleSetting));
    }
    if (display_mode.notation != expr::Notation::Normal) {
        add_line(std::format("{}\t{}\t{}", kModeType, kNotationSetting,
                             display_mode.notation == expr::Notation::Scientific ? "sci" : "eng"));
    }
    if (display_mode.fix) {
        add_line(std::format("{}\t{}\t{}", kModeType, kDecimalsSetting, *display_mode.fix));
    }
    if (window != graph::Window{}) {
        add_line(std::format("{}\t{}\t{}\t{}\t{}", kWindowType, expr::format_exact(window.x_min),
                             expr::format_exact(window.x_max), expr::format_exact(window.y_min),
                             expr::format_exact(window.y_max)));
    }
    for (const auto& [name, value] : variables) {  // A to Z, then a to z
        add_line(std::format("{}\t{}\t{}", kVariableType, name, expr::format_exact(value)));
    }
    for (const auto& [digit, function] : functions) {  // Y1 to Y9, then Y0
        add_line(std::format("{}\t{}\t{}", kFunctionType, digit, function.text));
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
    std::array<bool, 3> has_setting{};  // a mode line for that Setting has passed its checks
    bool has_window = false;            // and a window line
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
        } else if (line->window) {
            if (has_window) {  // the first one counts
                note(std::format("line {}: the window is given twice", line_number));
            } else {
                has_window = true;
                parsed.window = *line->window;
            }
        } else if (line->variable) {
            const auto [name, value] = *line->variable;
            if (parsed.variables.contains(name)) {  // keep the first one, for :recover
                note(std::format("line {}: the variable {} is given twice", line_number, name));
            } else {
                parsed.variables[name] = value;
            }
        } else if (line->function) {
            auto& [digit, function] = *line->function;
            if (parsed.functions.contains(digit)) {  // keep the first one, as for a variable
                note(std::format("line {}: the function {} is given twice", line_number,
                                 expr::function_name(digit)));
            } else {
                parsed.functions[digit] = std::move(function);
            }
        } else {  // a mode line
            const ModeLine& mode = *line->mode;
            bool& seen = has_setting[static_cast<std::size_t>(mode.setting)];
            if (seen) {  // two different values, or the same one twice: the first one counts
                note(std::format("line {}: {} is given twice", line_number,
                                 setting_name(mode.setting)));
            } else {
                seen = true;
                use_mode_line(mode, parsed);
            }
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
