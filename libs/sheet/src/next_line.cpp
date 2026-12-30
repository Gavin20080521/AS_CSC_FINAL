// What the app types on a new line for the derivative and the integral of a curve, and into a new
// table of its values (docs/07-mac-app.md, section 3, steps 19, 20 and 22). The line of the curve
// stays as it is.

#include <algorithm>
#include <array>
#include <cstddef>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "calc/expr/display.hpp"
#include "calc/expr/limits.hpp"
#include "calc/sheet/derivative.hpp"
#include "calc/sheet/editor.hpp"
#include "calc/sheet/heading.hpp"
#include "calc/sheet/reader.hpp"
#include "calc/sheet/sheet.hpp"
#include "random_line.hpp"

namespace calc::sheet {
namespace {

// How many ' there are already, if one more behind the text is the derivative of all of it: 0 for
// (x+1), 1 for (x^2)' and sin(x)'. Nothing for other texts, such as (x+1)(x-1); and sin(x) is one
// of them, because (sin(x))' says more clearly what it is.
std::optional<std::size_t> primes_behind(std::string_view text) {
    const std::vector<Token> tokens = tokenize(text).tokens;
    const bool function = tokens[0].kind == TokenKind::Word && find_known_name(tokens[0].text);
    std::size_t k = function ? 1 : 0;
    if (tokens[k].kind != TokenKind::Open) return std::nullopt;
    int depth = 0;
    for (; tokens[k].kind != TokenKind::End; ++k) {
        if (tokens[k].kind == TokenKind::Open) ++depth;
        if (tokens[k].kind == TokenKind::Close && --depth == 0) break;
    }
    if (tokens[k].kind == TokenKind::End) return std::nullopt;
    std::size_t primes = 0;
    while (tokens[++k].kind == TokenKind::Prime) ++primes;
    if (tokens[k].kind != TokenKind::End || (function && primes == 0)) return std::nullopt;
    return primes;
}

}  // namespace

std::string Sheet::body_text(std::size_t i) const {
    const Line& line = lines_[i];
    const std::vector<Token> tokens = tokenize(line.text).tokens;
    std::size_t first = 0;
    std::size_t last = tokens.size() - 1;  // the End
    const std::size_t at =
        std::min(first_sign(tokens, TokenKind::Equals), first_sign(tokens, TokenKind::Tilde));
    if (at < last) {
        const bool y = tokens[0].kind == TokenKind::Word && tokens[0].text == "y";
        (y ? first : last) = y ? at + 1 : at;  // y = x^2, and x^2 = with nothing behind it
    }
    if (first >= last) return "";
    std::string text =
        line.text.substr(tokens[first].from, tokens[last - 1].to - tokens[first].from);
    switch (tokens[first].kind) {
        case TokenKind::Plus:
        case TokenKind::Times:
        case TokenKind::Divide:
        case TokenKind::Caret:
            text.insert(0, "Ans");  // the line goes on from the result above
            break;
        default:
            break;
    }
    Editor editor(text, names_, line.parameter);
    editor.finish();  // closes what is still open, as in sin(x
    return editor.text();
}

std::string Sheet::derivative_text(std::size_t i) const {
    const Line& line = lines_[i];
    if (!line.has_curve() || line.distribution || line.shape != CurveShape::Line) return "";
    if (!line.curve_name.empty()) {
        const DerivativeName name = split_derivative_name(line.curve_name);
        if (name.order == kMaxDerivativeOrder) return "";
        return line.curve_name + (name.function == "y" ? "'" : "'(x)");
    }
    if (std::ranges::contains(y_lines_, i)) return "y'";
    if (line.parameter != "x" || line.fit) return "";  // y(t) = t + y'(2)
    std::string body = body_text(i);
    const std::optional<std::size_t> primes = primes_behind(body);
    if (primes == kMaxDerivativeOrder) return "";
    const std::string text = primes ? body + "'" : "(" + body + ")'";
    return text.size() <= expr::kMaxInputLength ? text : "";
}

std::string Sheet::integrand_text(std::size_t i) const {
    const Line& line = lines_[i];
    if (!line.has_curve() || line.distribution || line.shape != CurveShape::Line) return "";
    if (!line.curve_name.empty()) {
        const bool y = split_derivative_name(line.curve_name).function == "y";
        return line.curve_name + (y ? "" : "(x)");
    }
    if (std::ranges::contains(y_lines_, i)) return "y";
    return line.parameter == "x" && !line.fit ? body_text(i) : "";
}

std::string Sheet::probability_text(std::size_t i) const {
    const Line& line = lines_[i];
    return line.distribution ? first_probability(*line.distribution, line.name) : "";
}

std::array<std::string, 2> Sheet::random_texts(stats::DistributionKind kind) const {
    const DistributionName& distribution = name_of(kind);
    std::string x = kind == stats::DistributionKind::Student ? "T" : "X";
    std::string_view others = "XYWVUTSRQ";
    for (int k = 1; names_.variables.contains(x) || names_.functions.contains(x) ||
                    names_.randoms.contains(x);) {
        x = others.empty() ? std::format("X{}", k++) : std::string(1, others.front());
        if (!others.empty()) others.remove_prefix(1);
    }
    const std::string text = std::format("{} ~ {}", x, distribution.start);
    const Sheet alone({text}, angle_mode_);
    return {text, alone.probability_text(0)};
}

Sheet::TableHeadings Sheet::table_headings(std::size_t i) const {
    const Line& line = lines_[i];
    if (line.distribution) {
        const TableSteps steps = table_steps(*line.distribution);
        const bool discrete = stats::is_discrete(line.distribution->kind);
        return {.x = "x",
                .curve = std::format("P({}{}x)", line.name, discrete ? "=" : "<"),
                .second = discrete ? std::format("P({}<=x)", line.name) : "",
                .steps = TypedSteps{expr::format_for_display(steps.from),
                                    expr::format_for_display(steps.to),
                                    expr::format_for_display(steps.step)}};
    }
    if (!line.has_curve()) return {};
    std::string curve = line.curve_name;
    if (curve.empty() && std::ranges::contains(y_lines_, i)) curve = "y";
    if (curve.empty() && line.fit) return {};
    return {.x = line.parameter,
            .curve = curve.empty() ? body_text(i) : curve + "(" + line.parameter + ")"};
}

std::vector<std::string> Sheet::fit_texts(std::size_t table, std::size_t column) const {
    // With x for the first column of the table
    constexpr std::array<std::string_view, 11> kFormulas{"m x + b",
                                                         "k x",
                                                         "a x^2 + b x + c",
                                                         "a x^3 + b x^2 + c x + d",
                                                         "a b^x",
                                                         "a e^(k x)",
                                                         "a e^(k x) + c",
                                                         "a x^n",
                                                         "a + b ln(x)",
                                                         "a sin(b x + c) + d",
                                                         "c/(1 + a e^(-k x))"};
    if (column == 0) return {};
    const std::vector<Column>& columns = tables_[table].columns();
    const auto name_of = [&](std::size_t c) -> std::string {
        if (!columns[c].name.empty()) return columns[c].name;
        const bool typed = columns[c].kind != ColumnKind::Calculated;
        return read_heading(columns[c].heading, typed, {}, names_).formula;
    };
    const std::string y = name_of(column);
    // f(x) = … says what f is.
    if (y.empty() || (tokenize(y).tokens.size() == 5 && y.ends_with(')'))) return {};
    const std::string x = columns[0].name.empty() ? "(" + name_of(0) + ")" : name_of(0);

    const auto is_free = [&](const std::string& name) {
        return !names_.variables.contains(name) && !names_.functions.contains(name) &&
               !std::ranges::contains(columns, name, &Column::name);
    };
    std::vector<std::string> texts;
    for (const std::string_view formula : kFormulas) {
        std::string text;
        bool all_free = false;
        for (int number = 0; !all_free; ++number) {
            all_free = true;
            text = y + " = ";
            for (std::size_t i = 0; i < formula.size(); ++i) {
                const std::size_t end =
                    std::min(formula.find_first_of(" ^/()+-", i), formula.size());
                const std::string word(formula.substr(i, end - i));
                if (word == "x") {
                    const bool wrapped = text.ends_with('(') && x.starts_with('(');  // ln(1/u)
                    text += wrapped ? x.substr(1, x.size() - 2) : x;
                } else if (word.size() == 1 && word[0] >= 'a' && word != "e") {
                    const std::string letter = word + (number > 0 ? std::to_string(number) : "");
                    all_free = all_free && is_free(letter);
                    text += letter;
                } else {
                    text += word;
                }
                if (end < formula.size()) text += formula[end];
                i = end;
            }
        }
        texts.push_back(std::move(text));
    }
    return texts;
}

}  // namespace calc::sheet
