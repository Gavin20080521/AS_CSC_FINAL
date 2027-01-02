// What the app types on a new line for the derivative and the integral of a curve, into a new table
// of its values, for the statistics of a column and for a matrix (docs/07-mac-app.md, section 3,
// steps 19, 20, 22 and 23). The line of the curve stays as it is.

#include <algorithm>
#include <array>
#include <cmath>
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
#include "names.hpp"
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
        if (opens(tokens[k].kind)) ++depth;
        if (closes(tokens[k].kind) && --depth == 0) break;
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
        const bool alone = at == 1 || (at == 4 && tokens[1].kind == TokenKind::Open &&
                                       tokens[2].kind == TokenKind::Word);
        const bool y = tokens[0].kind == TokenKind::Word && tokens[0].text == "y" && alone;
        // y = x^2 and y(t) = t^2, but also x^2 = and y(2) x = with nothing behind the =
        (y ? first : last) = y ? at + 1 : at;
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

// The letter that a new line uses with the function of `line`: the t of h(t) = …, unless another
// line or a table says what t is.
std::string Sheet::letter_beside(const Line& line) const {
    const bool taken =
        names_.variables.contains(line.parameter) ||
        std::ranges::any_of(tables_, [&line](const Table& table) {
            return std::ranges::contains(table.columns(), line.parameter, &Column::name);
        });
    return line.parameter.empty() || taken ? "x" : line.parameter;
}

std::string Sheet::derivative_text(std::size_t i) const {
    const Line& line = lines_[i];
    if (!line.has_curve() || line.distribution || line.shape != CurveShape::Line ||
        !line.problem.message.empty()) {  // without a value for any x
        return "";
    }
    if (!line.curve_name.empty()) {
        const DerivativeName name = split_derivative_name(line.curve_name);
        if (name.order == kMaxDerivativeOrder) return "";
        const std::string derivative = line.curve_name + "'";
        if (name.function == "y") return derivative;
        const auto there = std::ranges::find(lines_, derivative, &Line::curve_name);
        return there != lines_.end() ? there->text : derivative + "(" + letter_beside(line) + ")";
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
    if (!line.has_curve() || line.distribution || line.shape != CurveShape::Line ||
        !line.problem.message.empty()) {
        return "";
    }
    if (!line.curve_name.empty()) {
        const bool y = split_derivative_name(line.curve_name).function == "y";
        return line.curve_name + (y ? "" : "(" + letter_beside(line) + ")");
    }
    if (std::ranges::contains(y_lines_, i)) return "y";
    return line.parameter == "x" && !line.fit ? body_text(i) : "";
}

std::string Sheet::probability_text(std::size_t i) const {
    const Line& line = lines_[i];
    return line.distribution ? first_probability(*line.distribution, line.name) : "";
}

std::string Sheet::random_name(stats::DistributionKind kind) const {
    std::string x = kind == stats::DistributionKind::Student ? "T" : "X";
    std::string_view others = "XYWVUTSRQ";
    for (int k = 1; names_.variables.contains(x) || names_.functions.contains(x) ||
                    names_.randoms.contains(x);) {
        x = others.empty() ? std::format("X{}", k++) : std::string(1, others.front());
        if (!others.empty()) others.remove_prefix(1);
    }
    return x;
}

std::array<std::string, 2> Sheet::random_texts(stats::DistributionKind kind) const {
    const std::string text = std::format("{} ~ {}", random_name(kind), name_of(kind).start);
    const Sheet alone({text}, angle_mode_);
    return {text, alone.probability_text(0)};
}

std::string Sheet::matrix_name() const {
    const auto is_free = [this](const std::string& name) {
        return !names_.variables.contains(name) && !names_.functions.contains(name) &&
               !names_.randoms.contains(name) &&
               std::ranges::none_of(tables_, [&name](const Table& table) {
                   return std::ranges::contains(table.columns(), name, &Column::name);
               });
    };
    // Without E(X), P(X < 3), the T of a transposed matrix, and letters that are mostly a list, a
    // distribution or a random variable
    for (const char letter : std::string_view("ABCDFGHJKMQRSUVW")) {
        if (is_free(std::string(1, letter))) return std::string(1, letter);
    }
    int k = 1;
    while (!is_free(std::format("A{}", k))) ++k;
    return std::format("A{}", k);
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

// What a line calls a column: "v", or "t^2" for one without a name.
std::string Sheet::column_text(std::size_t table, std::size_t column) const {
    const Column& found = tables_[table].columns()[column];
    if (!found.name.empty()) return found.name;
    const bool typed = found.kind != ColumnKind::Calculated;
    return read_heading(found.heading, typed, {}, names_).formula;
}

bool Sheet::is_frequency(std::size_t table, std::size_t column) const {
    const Column& found = tables_[table].columns()[column];
    const bool called_so = std::ranges::any_of(
        std::array{"f", "freq", "frequency"},
        [&found](const char* name) { return is_same_in_any_case(found.name, name); });
    if (!called_so || !found.note.empty()) return false;
    bool any = false;
    for (const double x : tables_[table].values(column)) {
        if (std::isnan(x)) continue;
        if (x < 0 || std::trunc(x) != x) return false;
        any = true;
    }
    return any;
}

std::string Sheet::statistics_text(std::size_t table, std::size_t column) const {
    const std::vector<Column>& columns = tables_[table].columns();
    const std::string text = column_text(table, column);
    if (text.empty() || columns[column].kind == ColumnKind::Words) return "";
    for (std::size_t c = 0; c < columns.size(); ++c) {
        if (c == column || !is_frequency(table, c)) continue;
        return std::format("stats({}, {})", text, columns[c].name);
    }
    return std::format("stats({})", text);
}

std::string Sheet::statistics_text(std::size_t i) const {
    if (lines_[i].kind != LineKind::List) return "";
    const std::string list = lines_[i].name.empty() ? body_text(i) : lines_[i].name;
    // On the next line, Ans would be the list itself.
    const bool uses_ans = std::ranges::contains(tokenize(list).tokens, "Ans", &Token::text);
    const std::string text = std::format("stats({})", list);
    return uses_ans || text.size() > expr::kMaxInputLength ? "" : text;
}

// What is in the ( ) of stats(v, f), or "" for other lines.
std::string Sheet::inside_statistics(std::size_t i) const {
    if (!lines_[i].statistics) return "";
    const std::string text = body_text(i);
    const std::size_t open = text.find('(');
    const std::size_t close = text.rfind(')');
    if (open == std::string::npos || close == std::string::npos) return "";
    const std::string inside = text.substr(open + 1, close - open - 1);
    return lines_[i].statistics->of_list ? inside : "[" + inside + "]";
}

std::string Sheet::histogram_text(std::size_t i) const {
    const std::string inside = inside_statistics(i);
    if (inside.empty()) return "";
    return std::format("histogram({}, {})", inside,
                       expr::format_for_display(lines_[i].statistics->good_width));
}

std::string Sheet::box_plot_text(std::size_t i) const {
    const std::string inside = inside_statistics(i);
    return inside.empty() ? "" : std::format("boxplot({})", inside);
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
    const std::string y = column_text(table, column);
    // f(x) = … says what f is.
    if (y.empty() || (tokenize(y).tokens.size() == 5 && y.ends_with(')'))) return {};
    std::string x = column_text(table, 0);
    if (columns[0].name.empty()) x = "(" + x + ")";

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
