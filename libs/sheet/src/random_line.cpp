#include "random_line.hpp"

#include <algorithm>
#include <cmath>
#include <format>
#include <utility>

#include "calc/expr/display.hpp"
#include "probability.hpp"

namespace calc::sheet {
namespace {

bool is_short(double x) { return expr::format_for_display(std::fabs(x)).size() <= 5; }

// `count` steps of 0.1, 0.5 or 20: 23 · 0.1 is 2.3000000000000003, but 23/10 is 2.3.
double steps_of(double step, double count) {
    return step < 1 ? count / std::round(1 / step) : count * step;
}

// Rounded to two digits of `size`, so that a number to type is short: 0.55 for 0.5505102572 where
// the standard deviation is 2.449489743. One that is short already stays as it is.
double tidy(double x, double size) {
    if (is_short(x) || !(size > 0)) return x;
    const double step = std::pow(10, std::floor(std::log10(size)) - 1);
    return steps_of(step, std::round(x / step));
}

// The nearest of 0.1, 0.2, 0.5, 1, 2, 5, 10 and so on.
double round_step(double size) {
    const double power = std::pow(10, std::floor(std::log10(size)));
    const double digits = size / power;  // from 1 to 10
    const double nearest = digits < 1.42 ? 1 : digits < 3.17 ? 2 : digits < 7.08 ? 5 : 10;
    return power < 1 ? nearest / std::round(1 / power) : nearest * power;
}

// The middle of a distribution, and how far most of it goes to both sides: the mean and the
// standard deviation, or if there are none, from the numbers that are as far out for N(0, 1).
std::pair<double, double> middle_and_size(const stats::Distribution& d) {
    const auto mean = stats::mean(d);
    const auto variance = stats::variance(d);
    if (mean && variance) return {*mean, std::sqrt(*variance)};
    const double low = stats::quantile(d, 0.16, 0.84);
    const double high = stats::quantile(d, 0.84, 0.16);
    return {(low + high) / 2, (high - low) / 2};
}

std::string with_real_minus(double x) {
    std::string text = expr::format_for_display(x);
    if (text.starts_with('-')) text.replace(0, 1, "−");
    return text;
}

}  // namespace

std::optional<RandomLine> read_random_line(std::span<const Token> tokens, const Names& names) {
    if (tokens.size() < 5 || tokens[0].kind != TokenKind::Word ||
        tokens[1].kind != TokenKind::Tilde) {
        return std::nullopt;
    }
    RandomLine line{.typed_name = tokens[0], .distribution = distribution_at(tokens, 2, names)};
    if (line.distribution == nullptr) return std::nullopt;
    line.name = random_name(tokens[0].text);
    std::vector<Token> number;
    int depth = 0;
    std::size_t k = 3;
    for (; tokens[k].kind != TokenKind::End; ++k) {
        const Token& token = tokens[k];
        if (token.kind == TokenKind::Open && depth++ == 0) continue;
        if (token.kind == TokenKind::Close && --depth == 0) break;
        if (token.kind == TokenKind::Comma && depth == 1) {
            line.numbers.push_back(std::exchange(number, {}));
        } else {
            number.push_back(token);
        }
    }
    line.closed = tokens[k].kind == TokenKind::Close;
    if (line.closed && tokens[k + 1].kind != TokenKind::End) return std::nullopt;
    if (!number.empty() || !line.numbers.empty()) line.numbers.push_back(std::move(number));
    for (std::vector<Token>& one : line.numbers) one.push_back({TokenKind::End});
    return line;
}

std::string described(const stats::Distribution& d) {
    const auto mean = stats::mean(d);
    const auto variance = stats::variance(d);
    if (!mean) return "no mean, and no standard deviation";
    std::string text = "mean " + with_real_minus(*mean);
    if (!variance) return text + ", but no standard deviation";
    return text + ", standard deviation " + with_real_minus(std::sqrt(*variance));
}

std::string first_probability(const stats::Distribution& d, std::string_view name) {
    const auto [middle, size] = middle_and_size(d);
    const auto smallest = stats::quantile(d, 0, 1);  // infinite if there is none
    const auto largest = stats::quantile(d, 1, 0);
    double from = middle - size;
    double to = middle + size;
    const bool discrete = stats::is_discrete(d.kind);
    if (discrete) {
        from = std::ceil(from - 1e-9);
        to = std::floor(to + 1e-9);
        if (from >= to) {  // the mean is 1 and the standard deviation 0.95
            from = std::round(middle) - 1;
            to = std::round(middle) + 1;
        }
    } else {
        from = tidy(from, size);
        to = tidy(to, size);
    }
    from = std::max(from, smallest);
    to = std::min(to, largest);
    const std::string_view sign = discrete ? "<=" : "<";
    return std::format("P({0} {1} {2} {1} {3})", expr::format_for_display(from), sign, name,
                       expr::format_for_display(to));
}

TableSteps table_steps(const stats::Distribution& d) {
    constexpr double kMostRows = 100;
    const auto [middle, size] = middle_and_size(d);
    if (stats::is_discrete(d.kind)) {
        const double from = stats::quantile(d, 1e-6, 1 - 1e-6);
        const double to = stats::quantile(d, 1 - 1e-6, 1e-6);
        const stats::View view = stats::good_view(d);
        TableSteps steps{std::max(std::ceil(view.from), stats::quantile(d, 0, 1)),
                         std::min(std::floor(view.to), stats::quantile(d, 1, 0))};
        if (steps.to - steps.from < kMostRows) return steps;
        steps = {std::max(from, std::round(middle) - kMostRows / 2),
                 std::min(to, std::round(middle) + kMostRows / 2)};
        return steps;
    }
    constexpr double kSizes = 3;  // to both sides of the middle
    // 55, 62.5, 70 and so on for N(100, 15): each half of the standard deviation
    if (d.kind == stats::DistributionKind::Normal && is_short(middle) && is_short(size / 2)) {
        return {middle - kSizes * size, middle + kSizes * size, size / 2};
    }
    const double step = round_step(size / 2.2);
    const double smallest = stats::quantile(d, 0, 1);  // infinite if there is none
    const double largest = stats::quantile(d, 1, 0);
    double first = std::floor((middle - kSizes * size) / step);
    double last = std::ceil((middle + kSizes * size) / step);
    if (std::isfinite(smallest)) first = std::max(first, std::ceil(smallest / step - 1e-9));
    if (std::isfinite(largest)) last = std::min(last, std::floor(largest / step + 1e-9));
    return {steps_of(step, first), steps_of(step, last), step};
}

}  // namespace calc::sheet
