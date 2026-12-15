#include "calc/expr/fraction.hpp"

#include <cmath>
#include <cstddef>
#include <format>
#include <utility>
#include <vector>

#include "calc/expr/lexer.hpp"

namespace calc::expr {

std::optional<Fraction> find_fraction(double value) {
    if (!std::isfinite(value)) return std::nullopt;  // not reached: results are finite (N1)
    const double target = std::fabs(value);

    // The continued fraction of the target: target = a0 + 1/(a1 + 1/(a2 + ...)), where every
    // a is a whole number, a1 and those after it at least 1. Cutting it off after a0, a1, a2,
    // ... gives the convergents h/k, each closer to the target than the one before, and each in
    // lowest terms. Any fraction as close as kFractionTolerance asks, within the limits, is one
    // of them (Legendre's theorem, decision D19). So the convergents are tried in turn, until
    // one is close enough or one is over a limit: those after it are never smaller.
    //
    // A convergent is a * (the last one) + (the one before it), for the numerators and the
    // denominators alike. Before a0 come 0/1 and then 1/0, so the first convergent is a0/1:
    // for a whole number, and for 0, that is the answer at once.
    std::int64_t numerator = 1;
    std::int64_t denominator = 0;
    std::int64_t numerator_before = 0;
    std::int64_t denominator_before = 1;
    double rest = target;  // a + 1/(the next a + ...): what is left to expand
    while (true) {
        const double a = std::floor(rest);
        // If a alone is over kMaxNumerator, so is the next numerator (the first time) or the
        // next denominator (after that). Checking it first keeps the products small.
        if (a > static_cast<double>(kMaxNumerator)) return std::nullopt;
        const auto whole = static_cast<std::int64_t>(a);
        const std::int64_t next_numerator = whole * numerator + numerator_before;
        const std::int64_t next_denominator = whole * denominator + denominator_before;
        if (next_numerator > kMaxNumerator || next_denominator > kMaxDenominator) {
            return std::nullopt;
        }
        numerator_before = std::exchange(numerator, next_numerator);
        denominator_before = std::exchange(denominator, next_denominator);

        const double approximation =
            static_cast<double>(numerator) / static_cast<double>(denominator);
        if (std::fabs(target - approximation) <= kFractionTolerance * target) {
            return Fraction{value < 0 ? -numerator : numerator, denominator};
        }
        const double left = rest - a;        // 1/(the next a + ...), between 0 and 1
        if (left == 0) return std::nullopt;  // the continued fraction ends here
        rest = 1 / left;
    }
}

std::string format_fraction(Fraction fraction) {
    if (fraction.denominator == 1) return std::format("{}", fraction.numerator);
    return std::format("{}/{}", fraction.numerator, fraction.denominator);
}

std::string format_as_fraction(double value, DisplayMode mode) {
    if (const std::optional<Fraction> fraction = find_fraction(value)) {
        return format_fraction(*fraction);
    }
    return format_for_display(value, mode);
}

bool ends_with_to_fraction(std::string_view line) {
    // The token before End, so that ►Frac counts too (step 13), and spaces after it do not.
    const Result<std::vector<Token>> tokens = tokenize(line);
    return tokens && tokens->size() >= 2 &&
           (*tokens)[tokens->size() - 2].kind == TokenKind::ToFraction;
}

}  // namespace calc::expr
