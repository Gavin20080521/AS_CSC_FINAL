#include "squares.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

#include "centered.hpp"
#include "orthogonal.hpp"

namespace calc::stats {
namespace {

bool are_finite(const std::vector<double>& column) {
    return std::ranges::all_of(column, [](double a) { return std::isfinite(a); });
}

}  // namespace

Unknowns linear_unknowns(const Model& model) {
    Unknowns linear = 0;
    for (std::size_t k = 0; k < model.unknowns(); ++k) {
        if (is_linear(model, linear | only(k))) linear |= only(k);
    }
    return linear;
}

Squares::Squares(const Model& model, const Samples& samples)
    : linear_set_(linear_unknowns(model)),
      y_(samples.y),
      length_of_y_(length_of(y_)),
      evaluation_(model, samples.inputs, samples.y.size()) {
    if (length_of_y_ > 0) size_of_y_ = length_of_y_;
    for (std::size_t k = 0; k < model.unknowns(); ++k) {
        (contains(linear_set_, k) ? linear_ : others_).push_back(k);
        if (!contains(linear_set_, k)) others_set_ |= only(k);
    }
}

Squares::Place Squares::place(std::vector<double> unknowns, bool with_slopes) {
    Place here;
    // The formula without the linear numbers, and what each of them is multiplied by
    for (const std::size_t k : linear_) unknowns[k] = 0;
    evaluation_.calculate(unknowns, linear_set_);
    here.rest = evaluation_.values();
    for (std::size_t i = 0; i < y_.size(); ++i) here.rest[i] = y_[i] - here.rest[i];
    if (!are_finite(here.rest)) return here;
    Orthogonal<double> factors;
    for (const std::size_t k : linear_) {
        std::vector<double> factor = evaluation_.derivative(k);
        if (!are_finite(factor)) return here;
        factors.add(std::move(factor));
    }
    const std::vector<double> times = factors.combine(factors.take_out(here.rest));
    if (!are_finite(times)) return here;
    for (std::size_t j = 0; j < linear_.size(); ++j) {
        if (std::fabs(times[j]) * factors.length(j) > kMostCancelled * size_of_y_) return here;
        unknowns[linear_[j]] = times[j];
    }
    double sum = 0;
    for (const double left : here.rest) sum += (left / size_of_y_) * (left / size_of_y_);
    if (with_slopes) {
        evaluation_.calculate(unknowns, others_set_);
        if (!(length_of(evaluation_.rounding()) <= kMostCancelled * size_of_y_)) return here;
        for (const std::size_t k : others_) {
            std::vector<double> slope = evaluation_.derivative(k);
            if (!are_finite(slope)) break;
            factors.take_out(slope);
            here.slopes.push_back(std::move(slope));
        }
    }
    here.unknowns = std::move(unknowns);
    if (std::isfinite(sum)) here.sum = sum;
    return here;
}

Squares::Improved Squares::improve(const std::vector<double>& unknowns, int steps) {
    constexpr double kFirstDamping = 1e-3;
    constexpr double kLeastDamping = 1e-14;
    constexpr double kLess = 0.1;
    constexpr double kMore = 8;
    constexpr int kMostTries = 12;
    constexpr double kNoChange = 1e-14;  // relative to the number
    constexpr double kSmallest = 1e-300;

    // The slope of √(x + b) is infinite where that is 0.
    const auto has_slopes = [this](const Place& p) { return p.slopes.size() == others_.size(); };

    Improved best{.place = with_slopes(unknowns)};
    if (!std::isfinite(best.place.sum) || !has_slopes(best.place)) return best;
    double damping = kFirstDamping;
    for (int step = 0; step < steps; ++step) {
        const Place& here = best.place;
        bool better = false;
        for (int tries = 0; tries < kMostTries && !better; ++tries) {
            // The change for which the formula, if it were linear, would leave the least. The
            // damping keeps it short, as if there were more samples that want no change at all.
            Orthogonal<double> system;
            for (std::size_t j = 0; j < others_.size(); ++j) {
                std::vector<double> column = here.slopes[j];
                const double length = std::max(length_of(column), kSmallest);
                column.resize(y_.size() + others_.size(), 0);
                column[y_.size() + j] = std::sqrt(damping) * length;
                system.add(std::move(column));
            }
            std::vector<double> rest = here.rest;
            rest.resize(y_.size() + others_.size(), 0);
            const std::vector<double> change = system.combine(system.take_out(rest));
            std::vector<double> next = here.unknowns;
            double largest = 0;  // relative to the number that is changed
            for (std::size_t j = 0; j < others_.size(); ++j) {
                double& value = next[others_[j]];
                largest = std::max(largest, std::fabs(change[j]) / (std::fabs(value) + kSmallest));
                value += change[j];
            }
            Place there = with_slopes(std::move(next));
            if (there.sum <= here.sum && has_slopes(there)) {
                better = true;
                best.settled = there.sum == here.sum || largest < kNoChange;
                best.place = std::move(there);
                damping = std::max(kLeastDamping, damping * kLess);
            } else {
                damping *= kMore;
            }
        }
        if (!better) best.settled = true;
        if (best.settled) break;
    }
    return best;
}

}  // namespace calc::stats
