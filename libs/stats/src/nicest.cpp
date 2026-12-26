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

using Column = std::vector<double>;

class Nicest {
  public:
    Nicest(const Model& model, const Samples& samples, std::vector<Wide> unknowns)
        : model_(model),
          evaluation_(model, samples.inputs, samples.y.size()),
          squares_(model, samples),
          unknowns_(std::move(unknowns)) {
        sum_ = squares_.at(doubles(unknowns_)).sum;
    }

    std::vector<Wide> found() {
        if (!std::isfinite(sum_)) return unknowns_;
        make_positive();
        for (const std::size_t k : squares_.others()) turn_back(k);
        return unknowns_;
    }

  private:
    static Column doubles(const std::vector<Wide>& unknowns) {
        Column high;
        for (const Wide& u : unknowns) high.push_back(u.high);
        return high;
    }

    // Takes other values for the numbers that are not linear, if the formula is the same with them.
    // Then each of the linear ones is what it was, or the opposite of that.
    bool take(const std::vector<Wide>& others, bool only_if_better = false) {
        const Squares::Place there = squares_.at(doubles(others));
        constexpr double kSame = 1e-9;
        constexpr double kRounding = 1e-20;
        if (!(std::fabs(there.sum - sum_) <= kSame * sum_ + kRounding * squares_.nothing()))
            return false;
        std::vector<Wide> next = others;
        int fewer_negative = 0;
        for (const std::size_t k : squares_.linear()) {
            next[k] = unknowns_[k];
            const double was = unknowns_[k].high;
            const double is = there.unknowns[k];
            if (std::fabs(is + was) >= std::fabs(is - was)) continue;
            next[k] = -unknowns_[k];
            fewer_negative += was < 0 ? 1 : -1;
        }
        if (only_if_better && fewer_negative <= 0) return false;
        unknowns_ = next;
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
        const std::vector<std::size_t>& others = squares_.others();
        constexpr std::size_t kMost = 6;
        if (others.size() > kMost) return;
        std::vector<bool> counts;  // the sign of a c in sin(b x + c) says nothing
        for (const std::size_t k : others) counts.push_back(turn_of(k).high == 0);
        const auto negative = [&](const std::vector<Wide>& unknowns) {
            int count = 0;
            for (std::size_t j = 0; j < others.size(); ++j) {
                if (counts[j] && unknowns[others[j]].high < 0) ++count;
            }
            return count;
        };
        std::vector<Unknowns> choices;
        for (Unknowns set = 1; set < only(others.size()); ++set) choices.push_back(set);
        std::ranges::stable_sort(choices, {}, [](Unknowns set) { return std::popcount(set); });
        for (const Unknowns set : choices) {
            std::vector<Wide> next = unknowns_;
            for (std::size_t j = 0; j < others.size(); ++j) {
                if (contains(set, j)) next[others[j]] = -next[others[j]];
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
    Evaluation<Wide> evaluation_;
    Squares squares_;
    std::vector<Wide> unknowns_;
    double sum_ = 0;
};

}  // namespace

std::vector<Wide> nicest(const Model& model, const Samples& samples, std::vector<Wide> unknowns) {
    return Nicest(model, samples, std::move(unknowns)).found();
}

}  // namespace calc::stats
