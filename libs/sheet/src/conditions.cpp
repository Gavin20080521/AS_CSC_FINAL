#include "conditions.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <format>
#include <limits>
#include <memory>
#include <span>
#include <tuple>

#include "calc/sheet/exact.hpp"
#include "calc/sheet/special.hpp"
#include "rational.hpp"

namespace calc::sheet {
namespace {

// Numbers this close, relative to their size, are the same.
constexpr double kSame = 1e-12;

bool uses_parameter(const Expression& e) { return uses_of(e).parameter; }

// One side of a condition that is P( ), or 1 - P( ).
struct Side {
    const Expression* probability = nullptr;
    bool rest = false;  // 1 - P( )
};
std::optional<Side> side_of(const Expression& e) {
    const auto is_it = [](const Expression& part) {
        return part.kind == Kind::Special && is_probability(part);
    };
    if (is_it(e)) return Side{&e};
    if (e.kind == Kind::Subtract && e.parts[0]->kind == Kind::Number && e.parts[0]->value == 1 &&
        is_it(*e.parts[1])) {
        return Side{e.parts[1].get(), true};
    }
    return std::nullopt;
}

class Evaluation {
  public:
    explicit Evaluation(expr::AngleMode angle_mode) : angle_mode_(angle_mode) {}

    std::optional<double> of(const ExpressionPtr& e, double letter) const {
        return evaluate(Prepared{.expression = e}, angle_mode_, letter);
    }

    // Those of all the parts of a Special.
    std::optional<std::array<double, kMostSpecialParts>> of_parts(const Expression& e,
                                                                  double letter) const {
        std::array<double, kMostSpecialParts> values{};
        for (std::size_t k = 0; k < e.parts.size(); ++k) {
            const auto value = of(e.parts[k], letter);
            if (!value) return std::nullopt;
            values[k] = *value;
        }
        return values;
    }

    std::optional<stats::Parts> of_probability(const Expression& e, double letter) const {
        const auto values = of_parts(e, letter);
        return values ? probability_of(e, std::span(*values).first(e.parts.size())) : std::nullopt;
    }

  private:
    expr::AngleMode angle_mode_;
};

// The probability that is typed on the other side of a P( ): 0.9999999999, whose distance from 1 a
// double has lost, but not its digits. The same for 1 - 0.0000000001.
std::optional<stats::Parts> typed_probability(const ExpressionPtr& e, const Evaluation& values) {
    const auto value = values.of(e, 0);
    if (!value) return std::nullopt;
    if (e->kind == Kind::Number) {
        if (const auto exact = rational::exact_number(e->name, e->value)) {
            const auto below = static_cast<double>(exact->below);
            return stats::Parts{static_cast<double>(exact->above) / below,
                                static_cast<double>(exact->below - exact->above) / below};
        }
    }
    if (e->kind == Kind::Subtract && e->parts[0]->kind == Kind::Number && e->parts[0]->value == 1) {
        if (const auto rest = values.of(e->parts[1], 0)) return stats::Parts{*value, *rest};
    }
    return stats::Parts{*value, 1 - *value};
}

// A condition whose one side is P( ) and whose other side is a number.
struct Plain {
    const Expression* probability = nullptr;
    stats::Parts wanted{};
};
std::optional<Plain> plain(const Condition& condition, const Evaluation& values) {
    for (const bool left : {true, false}) {
        const Prepared& one = left ? condition.left : condition.right;
        const ExpressionPtr& other = (left ? condition.right : condition.left).expression;
        const std::optional<Side> side = side_of(*one.expression);
        if (!side || uses_parameter(*other)) continue;
        auto wanted = typed_probability(other, values);
        if (!wanted) continue;
        if (side->rest) std::swap(wanted->inside, wanted->outside);
        return Plain{side->probability, *wanted};
    }
    return std::nullopt;
}

class LetterFinder {
  public:
    LetterFinder(const Condition& condition, expr::AngleMode angle_mode, const Interval& range,
                 std::string_view letter)
        : condition_(condition),
          values_(angle_mode),
          range_(range),
          letter_(letter),
          plain_(plain(condition, values_)) {
        for (const Prepared* side : {&condition.left, &condition.right}) {
            find_ends(*side->expression);
        }
    }

    FoundLetter find() {
        if (plain_ && !(plain_->wanted.inside >= 0 && plain_->wanted.outside >= 0)) {
            return {.problem = "A probability is a number from 0 to 1"};
        }
        if (plain_ && (plain_->wanted.inside == 0 || plain_->wanted.outside == 0)) {
            return {.problem = std::format("There is no single {} that gives this", letter_)};
        }
        std::vector<Sample> samples = sampled(first_grid());
        if (!whole_) add_edges(samples);
        add_levels(samples);
        add_turns(samples);
        find_crossings(samples);
        if (along_) {
            return {.problem = std::format("There is no single {} that gives this", letter_)};
        }
        std::ranges::sort(found_.values);
        const auto same = std::ranges::unique(found_.values, [](double a, double b) {
            return std::fabs(a - b) <= kSame * std::max(std::fabs(a), std::fabs(b));
        });
        found_.values.erase(same.begin(), same.end());
        std::ranges::sort(found_.neighbors);
        const auto twice = std::ranges::unique(found_.neighbors);
        found_.neighbors.erase(twice.begin(), twice.end());
        if (found_.values.empty() && found_.neighbors.empty()) found_.problem = why_none();
        return std::move(found_);
    }

  private:
    // How far the left side is above the right one, for one value of the letter. Nothing where a
    // side has no value, as where the standard deviation would be negative.
    struct Sample {
        double at = 0;
        std::optional<double> difference{};
    };

    // An end of a P( ), or the number of P(X = k).
    struct End {
        const Expression* probability = nullptr;
        std::size_t part = 0;
    };

    void find_ends(const Expression& e) {
        if (e.kind == Kind::Special && distribution_kind(e)) {
            const bool discrete = stats::is_discrete(*distribution_kind(e));
            const NumberParts numbers = number_parts(e);
            for (std::size_t k = 0; k < e.parts.size(); ++k) {
                const bool changes = uses_parameter(*e.parts[k]);
                const bool number = k >= numbers.first && k < numbers.first + numbers.count;
                const bool tries = number && k == numbers.first &&
                                   *distribution_kind(e) == stats::DistributionKind::Binomial;
                if (changes && (tries || (!number && discrete)) && is_whole(e.parts[k])) {
                    whole_ = true;
                }
                if (!number && is_probability(e) && uses_parameter(e)) ends_.push_back({&e, k});
            }
        }
        const std::size_t count = e.kind == Kind::Call ? 1 : e.parts.size();
        for (std::size_t k = 0; k < count; ++k) find_ends(*e.parts[k]);
    }

    // Whether this is a whole number where the letter is one: k, -k and k + 1, but not z/2.
    bool is_whole(const ExpressionPtr& e) const {
        return std::ranges::all_of(std::array{1.0, 2.0, 3.0, 4.0, 5.0}, [&](double k) {
            const auto value = values_.of(e, k);
            return !value || std::round(*value) == *value;
        });
    }

    std::optional<double> difference(double at) const {
        if (plain_) {
            const auto parts = values_.of_probability(*plain_->probability, at);
            if (!parts) return std::nullopt;
            // From the smaller of the two, which has all of its digits.
            const auto& [inside, outside] = plain_->wanted;
            return inside <= outside ? parts->inside - inside : outside - parts->outside;
        }
        const auto left = values_.of(condition_.left.expression, at);
        const auto right = values_.of(condition_.right.expression, at);
        if (!left || !right) return std::nullopt;
        return *left - *right;
    }
    double size(double at) const {
        if (plain_) return std::min(plain_->wanted.inside, plain_->wanted.outside);
        const double left = values_.of(condition_.left.expression, at).value_or(0);
        const double right = values_.of(condition_.right.expression, at).value_or(0);
        return std::max(std::fabs(left), std::fabs(right));
    }

    // ---- Where to look ----

    std::vector<double> first_grid() const {
        std::vector<double> grid{0};
        const auto add = [&grid](double x) {
            grid.push_back(x);
            grid.push_back(-x);
        };
        if (whole_) {
            for (int k = 1; k <= 200; ++k) add(k);
            for (int k = 19; k <= 72; ++k) add(std::round(std::pow(10, k / 8.0)));  // to 10^9
        } else {
            for (int k = -96; k <= 96; ++k) add(std::pow(10, k / 8.0));
            for (int k = 2; k <= 96; ++k) grid.push_back(1 - std::pow(10, -k / 8.0));
        }
        for (const double end : {range_.from, range_.to}) {
            if (std::isfinite(end)) grid.push_back(whole_ ? std::round(end) : end);
        }
        return grid;
    }

    std::vector<Sample> sampled(std::vector<double> grid) const {
        std::erase_if(grid, [this](double x) { return x < range_.from || x > range_.to; });
        std::ranges::sort(grid);
        const auto twice = std::ranges::unique(grid);
        grid.erase(twice.begin(), twice.end());
        std::vector<Sample> samples;
        for (const double x : grid) samples.push_back({x, difference(x)});
        return samples;
    }

    static void add(std::vector<Sample>& samples, std::vector<Sample> more) {
        std::ranges::move(more, std::back_inserter(samples));
        std::ranges::sort(samples, {}, &Sample::at);
        const auto twice = std::ranges::unique(samples, {}, &Sample::at);
        samples.erase(twice.begin(), twice.end());
    }

    // U(a, 10) is there up to a = 10 only: looks closely before such an edge.
    void add_edges(std::vector<Sample>& samples) const {
        std::vector<Sample> more;
        for (std::size_t i = 0; i + 1 < samples.size(); ++i) {
            const bool first = samples[i].difference.has_value();
            if (first == samples[i + 1].difference.has_value()) continue;
            const double start = first ? samples[i].at : samples[i + 1].at;
            double inside = start;
            double outside = first ? samples[i + 1].at : samples[i].at;
            for (int k = 0; k < 100; ++k) {
                const double middle = inside + (outside - inside) / 2;
                if (middle == inside || middle == outside) break;
                (difference(middle) ? inside : outside) = middle;
            }
            for (int k = 0; k <= 24; ++k) {
                const double at = inside + (start - inside) * std::pow(10, -k / 2.0);
                more.push_back({at, difference(at)});
            }
        }
        add(samples, std::move(more));
    }

    // Where an end is as far into the distribution as `level` says: X is below it with this
    // probability. There the P( ) changes, however narrow the distribution is.
    void add_levels(std::vector<Sample>& samples) const {
        constexpr std::array kLevels{1e-9, 1e-5, 1e-3, 0.02, 0.1,      0.25,     0.4,     0.5,
                                     0.6,  0.75, 0.9,  0.98, 1 - 1e-3, 1 - 1e-5, 1 - 1e-9};
        std::vector<Sample> more;
        for (const End& end : ends_) {
            const auto below = [&](double at) -> std::optional<double> {
                const auto parts = values_.of_parts(*end.probability, at);
                if (!parts || !std::isfinite((*parts)[end.part])) return std::nullopt;
                const auto count = end.probability->parts.size();
                const auto d = distribution_of(*end.probability, std::span(*parts).first(count));
                if (!d) return std::nullopt;
                return stats::up_to(*d, (*parts)[end.part]).inside;
            };
            std::optional<double> before;
            for (std::size_t i = 0; i < samples.size(); ++i) {
                const std::optional<double> here = below(samples[i].at);
                for (const double level : kLevels) {
                    if (!before || !here || (*before < level) == (*here < level)) continue;
                    const double at =
                        where([&](double x) { return below(x).value_or(level) < level; },
                              samples[i - 1].at, samples[i].at);
                    more.push_back({at, difference(at)});
                    if (whole_) more.push_back({at + 1, difference(at + 1)});
                }
                before = here;
            }
        }
        add(samples, std::move(more));
    }

    // The last number from a on for which `test` is as it is for a. It is not so for b.
    template <class Test>
    double where(Test test, double a, double b) const {
        const bool first = test(a);
        for (int k = 0; k < 200; ++k) {
            double middle = a + (b - a) / 2;
            if (whole_) middle = std::floor(middle);
            if (middle <= a || middle >= b) break;
            if (!whole_ && b - a <= 1e-6 * std::fabs(middle)) break;
            (test(middle) == first ? a : b) = middle;
        }
        return a;
    }

    // Between two numbers that are too small, P(a < X < a + 10) can be large enough: finds the top
    // of each hill below 0, and the bottom of each valley above 0.
    void add_turns(std::vector<Sample>& samples) {
        std::vector<Sample> more;
        for (std::size_t i = 1; i + 1 < samples.size(); ++i) {
            const auto& [before, here, after] = std::tie(
                samples[i - 1].difference, samples[i].difference, samples[i + 1].difference);
            if (!before || !here || !after) continue;
            const double sign = *here < 0 ? -1 : 1;
            const double least = sign * *here;
            if (least == 0 || sign * *before < least || sign * *after < least ||
                (*before == *here && *after == *here)) {
                continue;
            }
            const Sample turn = turn_between(samples[i - 1].at, samples[i + 1].at, sign);
            more.push_back(turn);
            if (turn.difference && (!nearest_.difference || std::fabs(*turn.difference) <
                                                                std::fabs(*nearest_.difference))) {
                nearest_ = turn;
            }
        }
        add(samples, std::move(more));
    }

    // Where sign · difference is lowest between a and b (golden section), or already below 0.
    Sample turn_between(double a, double b, double sign) const {
        constexpr double kGolden = 0.6180339887498949;
        const auto at = [&](double x) {
            if (whole_) x = std::round(x);
            const auto value = difference(x);
            return std::pair(x, value ? sign * *value : std::numeric_limits<double>::infinity());
        };
        auto left = at(b - kGolden * (b - a));
        auto right = at(a + kGolden * (b - a));
        for (int k = 0; k < 80; ++k) {
            if (left.second < 0 || right.second < 0) break;
            if (left.second < right.second) {
                b = right.first;
                right = left;
                left = at(b - kGolden * (b - a));
            } else {
                a = left.first;
                left = right;
                right = at(a + kGolden * (b - a));
            }
            if (!(left.first < right.first)) break;
        }
        const auto& best = left.second < right.second ? left : right;
        if (!std::isfinite(best.second)) return {best.first, std::nullopt};
        return {best.first, sign * best.second};
    }

    // ---- The numbers ----

    void find_crossings(const std::vector<Sample>& samples) {
        for (std::size_t i = 0; i < samples.size(); ++i) {
            const auto& [at, here] = samples[i];
            if (!here) continue;
            if (is_zero(at, *here)) {
                along_ = along_ || (i > 0 && samples[i - 1].difference &&
                                    is_zero(samples[i - 1].at, *samples[i - 1].difference) &&
                                    (whole_ || at - samples[i - 1].at > 1e-6 * std::fabs(at)));
                add_value(at);
                continue;
            }
            if (i == 0 || !samples[i - 1].difference) continue;
            const Sample& before = samples[i - 1];
            if (is_zero(before.at, *before.difference) || (*before.difference < 0) == (*here < 0)) {
                continue;
            }
            if (whole_) {
                const bool negative = *before.difference < 0;
                const double last =
                    where([&](double k) { return (difference(k).value_or(0) < 0) == negative; },
                          before.at, at);
                add_neighbor(last);
                add_neighbor(last + 1);
                continue;
            }
            const double found = stats::crossing(
                [this](double x) { return difference(x).value_or(0); }, before.at, at);
            // Where a side jumps over the other one, there is no number that is right.
            const auto left = difference(found);
            if (left && std::fabs(*left) <= 1e-6 * size(found)) add_value(found);
        }
    }

    bool is_zero(double at, double difference) const {
        return std::fabs(difference) <= (whole_ ? kSame * size(at) : 0);
    }

    void add_value(double value) {
        if (range_.contains(value)) found_.values.push_back(value);
    }
    void add_neighbor(double value) {
        const auto here = difference(value);
        if (here && is_zero(value, *here)) return add_value(value);
        if (range_.contains(value)) found_.neighbors.push_back(value);
    }

    // P( ) never gets to 0.5, but for some a it is 0.2611173197.
    std::string why_none() const {
        const bool left = uses_parameter(*condition_.left.expression);
        if (!plain_ || !nearest_.difference || !range_.contains(nearest_.at)) {
            return std::format("No {} gives this", letter_);
        }
        // The place of a flat top is only known to about half of the digits.
        const double at = std::strtod(std::format("{:.6g}", nearest_.at).c_str(), nullptr);
        const auto value_at = [&](double x) {
            return values_.of((left ? condition_.left : condition_.right).expression, x)
                .value_or(0);
        };
        const std::string text =
            std::format("No {} gives this. The nearest is {}", letter_, shown_number(value_at(at)));
        // P(120 < X < b) gets nearer and nearer to P(X > 120), but not at one b.
        constexpr double kFarther = 1000;
        if (std::fabs(value_at(kFarther * at) - value_at(at)) < 1e-9) return text;
        return std::format("{}, for {} = {}", text, letter_, shown_number(at));
    }

    const Condition& condition_;
    Evaluation values_;
    Interval range_;
    std::string letter_;
    std::optional<Plain> plain_{};
    std::vector<End> ends_{};
    bool whole_ = false;  // only whole numbers can be right
    bool along_ = false;  // more than one number next to each other is right
    Sample nearest_{};    // the turn with the smallest difference
    FoundLetter found_{};
};

}  // namespace

FoundLetter find_letter(const Condition& condition, expr::AngleMode angle_mode,
                        const Interval& range, std::string_view letter) {
    return LetterFinder(condition, angle_mode, range, letter).find();
}

std::optional<OneSided> one_sided(const Condition& condition, expr::AngleMode angle_mode) {
    const Evaluation values(angle_mode);
    const std::optional<Plain> found = plain(condition, values);
    if (!found || found->probability->special->id != SpecialId::Between) return std::nullopt;
    const Expression& e = *found->probability;
    if (uses_parameter(*e.parts[0]) || uses_parameter(*e.parts[1])) return std::nullopt;
    const auto from = values.of(e.parts[0], 0);
    const auto to = values.of(e.parts[1], 0);
    if (!from || !to || std::isfinite(*from) == std::isfinite(*to)) return std::nullopt;
    const auto& [inside, outside] = found->wanted;
    if (!(inside > 0 && outside > 0)) return std::nullopt;
    if (std::isfinite(*to)) return OneSided{*to, {inside, outside}};
    return OneSided{*from, {outside, inside}};
}

std::optional<std::pair<double, double>> two_numbers(stats::DistributionKind kind,
                                                     const OneSided& first,
                                                     const OneSided& second) {
    if (kind != stats::DistributionKind::Normal && kind != stats::DistributionKind::Uniform) {
        return std::nullopt;
    }
    // Both are a place and a scale: end = place + scale · u, where u is what the end is for N(0, 1)
    // or U(0, 1).
    const auto standard = [kind](const OneSided& side) {
        return stats::quantile({kind, 0, 1}, side.below.inside, side.below.outside);
    };
    const double u = standard(first);
    const double v = standard(second);
    const double scale = (second.end - first.end) / (v - u);
    const double place = first.end - scale * u;
    if (!(scale > 0) || !std::isfinite(scale) || !std::isfinite(place)) return std::nullopt;
    if (kind == stats::DistributionKind::Normal) return std::pair(place, scale);
    return std::pair(place, place + scale);
}

}  // namespace calc::sheet
