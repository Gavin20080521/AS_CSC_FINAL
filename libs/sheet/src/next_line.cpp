// What the app types on a new line for the derivative and the integral of a curve, and into a new
// table of its values (docs/07-mac-app.md, section 3, steps 19, 20 and 22). The line of the curve
// stays as it is.

#include <algorithm>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "calc/expr/limits.hpp"
#include "calc/sheet/derivative.hpp"
#include "calc/sheet/editor.hpp"
#include "calc/sheet/sheet.hpp"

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
    const auto equals = std::ranges::find(tokens, TokenKind::Equals, &Token::kind);
    if (equals != tokens.end()) {
        const auto at = static_cast<std::size_t>(equals - tokens.begin());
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
    if (!line.has_curve()) return "";
    if (!line.curve_name.empty()) {
        const DerivativeName name = split_derivative_name(line.curve_name);
        if (name.order == kMaxDerivativeOrder) return "";
        return line.curve_name + (name.function == "y" ? "'" : "'(x)");
    }
    if (std::ranges::contains(y_lines_, i)) return "y'";
    if (line.parameter != "x") return "";  // y(t) = t + y'(2)
    std::string body = body_text(i);
    const std::optional<std::size_t> primes = primes_behind(body);
    if (primes == kMaxDerivativeOrder) return "";
    const std::string text = primes ? body + "'" : "(" + body + ")'";
    return text.size() <= expr::kMaxInputLength ? text : "";
}

std::string Sheet::integrand_text(std::size_t i) const {
    const Line& line = lines_[i];
    if (!line.has_curve()) return "";
    if (!line.curve_name.empty()) {
        const bool y = split_derivative_name(line.curve_name).function == "y";
        return line.curve_name + (y ? "" : "(x)");
    }
    if (std::ranges::contains(y_lines_, i)) return "y";
    return line.parameter == "x" ? body_text(i) : "";
}

Sheet::TableHeadings Sheet::table_headings(std::size_t i) const {
    const Line& line = lines_[i];
    if (!line.has_curve()) return {};
    std::string curve = line.curve_name;
    if (curve.empty() && std::ranges::contains(y_lines_, i)) curve = "y";
    return {.x = line.parameter,
            .curve = curve.empty() ? body_text(i) : curve + "(" + line.parameter + ")"};
}

}  // namespace calc::sheet
