#include "nicest.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstddef>

#include "evaluation.hpp"
#include "orthogonal.hpp"
#include "squares.hpp"

namespace calc::stats {
namespace {

class Nicest {
  public:
    Nicest(const Model& model, const Samples& samples, std::vector<Wide> unknowns)
        : model_(model),
          samples_(samples),
          evaluation_(model, samples.inputs, samples.y.size()),
          unknowns_(std::move(unknowns)) {
        const Unknowns linear = linear_unknowns(model);
        for (std::size_t k = 0; k < model.unknowns(); ++k) {
            (contains(linear, k) ? linear_ : others_).push_back(k);
        }
        std::vector<Wide> same = unknowns_;
        values_ = solve(same);
    }

    std::vector<Wide> found() {
        if (values_.empty()) return unknowns_;
        make_positive();
        for (const std::size_t k : others_) turn_back(k);
        return unknowns_;
    }

  private:
    // Gives the linear numbers the values that are best for the others. Returns the values of the
    // formula, or none if it has none for a sample.
    std::vector<Wide> solve(std::vector<Wide>& unknowns) {
        const auto is_finite = [](const std::vector<Wide>& column) {
            return std::isfinite(length_of(column).high);
        };
        for (const std::size_t k : linear_) unknowns[k] = Wide{};
        evaluation_.calculate(unknowns, linear_unknowns(model_));
        const std::vector<Wide> without = evaluation_.values();
        std::vector<Wide> rest;
        for (std::size_t i = 0; i < without.size(); ++i) {
            rest.push_back(Wide{samples_.y[i]} - without[i]);
        }
        if (!is_finite(rest)) return {};
        Orthogonal<Wide> factors;
        for (const std::size_t k : linear_) {
            std::vector<Wide> factor = evaluation_.derivative(k);
            if (!is_finite(factor)) return {};
            factors.add(std::move(factor));
        }
        const std::vector<Wide> times = factors.combine(factors.take_out(rest));
        for (std::size_t j = 0; j < linear_.size(); ++j) unknowns[linear_[j]] = times[j];
        for (std::size_t i = 0; i < rest.size(); ++i) rest[i] = Wide{samples_.y[i]} - rest[i];
        return rest;
    }

    // Takes other values for the numbers that are not linear, if the formula is the same with them.
    // The linear ones can change too: the d of c/(1 + e^(-k (x - h))) + d is d + c for -k.
    bool take(std::vector<Wide> next, bool only_if_better = false) {
        constexpr double kSame = 1e-15;  // the samples have no more digits, nor has π
        std::vector<Wide> change = solve(next);
        if (change.empty()) return false;
        subtract(change, Wide{1}, values_);
        if (!(length_of(change).high <= kSame * length_of(values_).high)) return false;
        const auto negative = [&](const std::vector<Wide>& unknowns) {
            return std::ranges::count_if(linear_,
                                         [&](std::size_t k) { return unknowns[k].high < 0; });
        };
        if (only_if_better && negative(next) >= negative(unknowns_)) return false;
        unknowns_ = std::move(next);
        return true;
    }

    // Whether all samples see only the shift of an angle when this number changes, as they do for
    // the c of sin(b x + c). Then this is how much of it is a whole turn; or else 0.
    Wide turn_of(std::size_t unknown) {
        evaluation_.calculate(unknowns_, only(unknown));
        const std::vector<Step>& steps = model_.steps();
        for (const Step& step : steps) {
            const bool is_wave = step.operation == Operation::Sin ||
                                 step.operation == Operation::Cos ||
                                 step.operation == Operation::Tan;
            if (!is_wave || !contains(evaluation_.uses(step.first), unknown)) continue;
            const std::vector<Wide> slopes = evaluation_.derivative(step.first, unknown);
            const auto [low, high] = std::ranges::minmax(slopes, {}, &Wide::high);
            const double size = std::max(std::fabs(low.high), std::fabs(high.high));
            if (size == 0 || high.high - low.high > 1e-12 * size) return {};
            const Wide turn = Wide{4} * expr::kHalfPi / slopes.front();
            return turn.high < 0 ? -turn : turn;
        }
        return {};
    }

    // Changes the signs of as few numbers as possible, so that as few as possible are negative.
    void make_positive() {
        constexpr std::size_t kMost = 6;
        if (others_.size() > kMost) return;
        std::vector<bool> counts;  // the sign of a c in sin(b x + c) says nothing
        for (const std::size_t k : others_) counts.push_back(turn_of(k).high == 0);
        const auto negative = [&](const std::vector<Wide>& unknowns) {
            int count = 0;
            for (std::size_t j = 0; j < others_.size(); ++j) {
                if (counts[j] && unknowns[others_[j]].high < 0) ++count;
            }
            return count;
        };
        std::vector<Unknowns> choices;
        for (Unknowns set = 1; set < only(others_.size()); ++set) choices.push_back(set);
        std::ranges::stable_sort(choices, {}, [](Unknowns set) { return std::popcount(set); });
        for (const Unknowns set : choices) {
            std::vector<Wide> next = unknowns_;
            for (std::size_t j = 0; j < others_.size(); ++j) {
                if (contains(set, j)) next[others_[j]] = -next[others_[j]];
            }
            if (negative(next) < negative(unknowns_)) take(next);
        }
    }

    // For the c of a sin(b x + c): half a turn more if that makes a positive, and then as many
    // whole turns less as there are.
    void turn_back(std::size_t unknown) {
        Wide turn = turn_of(unknown);
        if (turn.high == 0) return;
        std::vector<Wide> next = unknowns_;
        next[unknown] = next[unknown] + turn;
        if (!take(next)) return;
        next = unknowns_;
        next[unknown] = next[unknown] + turn * Wide{0.5};
        take(next, true);
        const Wide whole = Wide{std::round(unknowns_[unknown].high / turn.high)};
        unknowns_[unknown] = unknowns_[unknown] - whole * turn;
    }

    const Model& model_;
    const Samples& samples_;
    std::vector<std::size_t> linear_;
    std::vector<std::size_t> others_;
    Evaluation<Wide> evaluation_;
    std::vector<Wide> unknowns_;
    std::vector<Wide> values_;  // of the formula for all samples
};

}  // namespace

std::vector<Wide> nicest(const Model& model, const Samples& samples, std::vector<Wide> unknowns) {
    return Nicest(model, samples, std::move(unknowns)).found();
}

}  // namespace calc::stats
