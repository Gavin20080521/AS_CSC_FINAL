#include "angles.hpp"

#include <algorithm>
#include <cstddef>
#include <format>
#include <ranges>
#include <utility>

#include "calc/expr/display.hpp"
#include "calc/expr/limits.hpp"
#include "calc/sheet/exact.hpp"
#include "names.hpp"
#include "symbols.hpp"

namespace calc::sheet {
namespace {

using expr::Builtin;

bool takes_angle(Builtin id) {
    return id == Builtin::Sin || id == Builtin::Cos || id == Builtin::Tan;
}

TokenKind kind_at(std::span<const Symbol> symbols, std::size_t i) {
    return symbols[std::min(i, symbols.size() - 1)].token.kind;  // the last one is End
}

// The place of the ) for the ( at `open`; or of the End, where everything is closed that is still
// open.
std::size_t closing(std::span<const Symbol> symbols, std::size_t open) {
    int depth = 0;
    for (std::size_t i = open; i + 1 < symbols.size(); ++i) {
        if (opens(kind_at(symbols, i))) ++depth;
        if (closes(kind_at(symbols, i)) && --depth == 0) return i;
    }
    return symbols.size() - 1;
}

// Whether the exponent whose ^ is at `caret` is -1 or (-1): sin^-1(x) is asin(x).
bool is_inverse(std::span<const Symbol> symbols, std::size_t caret) {
    std::size_t sign = caret + 1;
    if (kind_at(symbols, sign) == TokenKind::Open) ++sign;
    return kind_at(symbols, sign) == TokenKind::Minus &&
           kind_at(symbols, sign + 1) == TokenKind::Number && symbols[sign + 1].token.value == 1;
}

// An angle for a message: "30", "−45", "π/6".
std::string angle_text(double value) {
    const std::optional<ExactNumber> exact = find_exact(value);
    if (exact && exact->form == ExactNumber::Form::Pi) return exact_text(*exact, true);
    std::string text = expr::format_for_display(value);
    if (text.starts_with('-')) text.replace(0, 1, "−");
    return text;
}

void add_new(std::vector<std::string>& texts, std::string text) {
    if (!std::ranges::contains(texts, text)) texts.push_back(std::move(text));
}

// The line `text`, where the angles are from, with a ° behind each: sin(30°), cos((90-35)°).
std::string with_degrees(std::string_view text, std::span<const OddAngle> angles) {
    std::vector<std::pair<std::size_t, std::string_view>> added;  // where, and what
    // From the last to the first: in sin(2cos 60), both angles end behind the 60, and the ° of the
    // inner one comes first.
    for (const OddAngle& odd : std::views::reverse(angles)) {
        const WrittenAngle& angle = odd.written;
        const std::size_t end = angle.tokens.back().to;
        if (angle.is_one_token()) {
            added.emplace_back(end, "°");
        } else {  // sin (2a)° would be the sine of 2a, so without parentheses there are two pairs
            added.emplace_back(angle.tokens.front().from, angle.bare ? "((" : "(");
            added.emplace_back(end, angle.bare ? ")°)" : ")°");
        }
    }
    std::ranges::stable_sort(added, {}, &std::pair<std::size_t, std::string_view>::first);
    std::string written;
    std::size_t done = 0;
    for (const auto& [at, sign] : added) {
        written += text.substr(done, at - done);
        written += sign;
        done = at;
    }
    return written += text.substr(done);
}

struct Angles {
    bool changes = false;  // with x
    bool wave = false;
};

// `changes` says whether the parameter changes with x: in f(2), that of f does not.
Angles look_for_wave(const Expression& e, bool changes) {
    if (e.kind == Kind::Parameter) return {.changes = changes};
    if (e.kind == Kind::Call && e.parts.size() > 1) {
        const Angles argument = look_for_wave(*e.parts[0], changes);
        const Angles inside = look_for_wave(*e.parts[1], argument.changes);
        return {inside.changes, argument.wave || inside.wave};
    }
    Angles all;
    for (const ExpressionPtr& part : e.parts) {
        const Angles found = look_for_wave(*part, changes);
        all.changes = all.changes || found.changes;
        all.wave = all.wave || found.wave;
    }
    if (e.kind == Kind::Builtin && takes_angle(e.builtin->id) && all.changes) all.wave = true;
    return all;
}

}  // namespace

bool WrittenAngle::is_one_token() const {
    const std::size_t sign = tokens.front().kind == TokenKind::Minus ? 1 : 0;
    return tokens.size() == sign + 1 &&
           (tokens.back().kind == TokenKind::Number || tokens.back().kind == TokenKind::Word);
}

std::vector<WrittenAngle> angles_in(std::span<const Token> tokens, const Names& names,
                                    std::string_view parameter) {
    std::vector<WrittenAngle> angles;
    const std::vector<Symbol> symbols = symbols_of(tokens, names, parameter);
    for (std::size_t i = 0; i < symbols.size(); ++i) {
        const Symbol& name = symbols[i];
        if (name.token.kind != TokenKind::Word || name.meaning != Meaning::Builtin ||
            !takes_angle(name.builtin->id)) {
            continue;
        }
        std::size_t first = i + 1;
        if (kind_at(symbols, first) == TokenKind::Caret) {  // sin^2(x)
            if (is_inverse(symbols, first)) continue;
            first = symbols[first].end;
        }
        WrittenAngle angle{.bare = kind_at(symbols, first) != TokenKind::Open};
        const std::size_t end = angle.bare ? name.end : closing(symbols, first);
        if (!angle.bare) ++first;
        for (; first < end; ++first) angle.tokens.push_back(symbols[first].token);
        // The parts of a word such as sinv_0 only know where the whole word is.
        const bool placed = !angle.tokens.empty() && angle.tokens.front().from >= name.token.to;
        if (placed) angles.push_back(std::move(angle));
    }
    return angles;
}

bool uses_angles(std::span<const Token> tokens, const Names& names, std::string_view parameter) {
    return std::ranges::any_of(symbols_of(tokens, names, parameter), [](const Symbol& symbol) {
        if (symbol.token.kind == TokenKind::Degree) return true;
        if (symbol.token.kind != TokenKind::Word) return false;
        if (symbol.meaning == Meaning::Special) return symbol.special->id == SpecialId::Angle;
        return symbol.meaning == Meaning::Builtin &&
               (takes_angle(symbol.builtin->id) || gives_angle(*symbol.builtin));
    });
}

AngleHint hint_about(std::span<const OddAngle> angles, std::string_view text,
                     expr::AngleMode angle_mode) {
    const bool in_degrees = angle_mode == expr::AngleMode::Degrees;
    const std::string_view unit = in_degrees ? "degrees" : "radians";
    const std::string_view other = in_degrees ? "radians" : "degrees";
    std::vector<std::string> values;      // of the angles that do not change with x
    std::vector<std::string> short_ones;  // "30°", "a°"
    bool all_short = true;
    for (const OddAngle& angle : angles) {
        if (angle.value) add_new(values, angle_text(*angle.value));
        if (!angle.written.is_one_token()) {
            all_short = false;
        } else {
            const std::vector<Token>& tokens = angle.written.tokens;
            add_new(short_ones,
                    (tokens.size() > 1 ? "−" : "") + shown_name(tokens.back().text) + "°");
        }
    }

    AngleHint hint;
    if (values.empty() || values.size() > 3) {
        hint.message = std::format("The {} in {}, not {}",
                                   angles.size() == 1 ? "angle is" : "angles are", unit, other);
    } else if (!in_degrees && values.size() == 1 && values[0].size() <= 6) {
        hint.message = std::format("{0} radians, not {0}°", values[0]);
    } else {
        hint.message = std::format("{} {}, not {}", listed(values), unit, other);
    }
    hint.use_button = in_degrees ? "Use Radians" : "Use Degrees";
    if (in_degrees) return hint;
    std::string written = with_degrees(text, angles);
    if (written.size() > expr::kMaxInputLength) return hint;
    hint.written = std::move(written);
    hint.write_button = "Write " + (all_short && short_ones.size() <= 2 ? listed(short_ones) : "°");
    return hint;
}

bool gives_angle(const expr::BuiltinInfo& function) {
    return function.id == Builtin::Asin || function.id == Builtin::Acos ||
           function.id == Builtin::Atan;
}

bool has_radians(const Expression& e) {
    if (e.kind == Kind::Constant && e.builtin->id == Builtin::Pi) return true;
    if (e.kind == Kind::Builtin && gives_angle(*e.builtin)) return true;
    return std::ranges::any_of(e.parts,
                               [](const ExpressionPtr& part) { return has_radians(*part); });
}

bool has_pi_above(const Expression& e) {
    if (e.kind == Kind::Constant && e.builtin->id == Builtin::Pi) return true;
    if (e.kind == Kind::Divide) return has_pi_above(*e.parts[0]);
    return std::ranges::any_of(e.parts,
                               [](const ExpressionPtr& part) { return has_pi_above(*part); });
}

bool is_wave(const Expression& prepared) { return look_for_wave(prepared, true).wave; }

}  // namespace calc::sheet
