#include "result.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

#include "last_steps.hpp"
#include "squares.hpp"

namespace calc::stats {
namespace {

using Column = std::vector<double>;

constexpr double kPrecision = std::numeric_limits<double>::epsilon() / 2;
constexpr double kMostRounding = 4;  // times what is expected

}  // namespace

Result::Result(const Model& model, const Samples& samples, std::vector<Wide> unknowns)
    : model_(model), samples_(samples), unknowns_(std::move(unknowns)) {
    if (const double length = length_of(samples.y); length > 0) unit_ = length;
    Evaluation<Wide> evaluation(model, samples.inputs, samples.y.size());
    evaluation.calculate(unknowns_, all_of(unknowns_.size()));
    for (std::size_t k = 0; k < unknowns_.size(); ++k) slopes_.add(evaluation.derivative(k));
    std::vector<Wide> rest = evaluation.values();
    for (std::size_t i = 0; i < rest.size(); ++i) rest[i] = Wide{samples.y[i]} - rest[i];
    rest_ = length_of(rest).high / unit_;
    find_rounding();
}

void Result::find_rounding() {
    constexpr double kStep = 1e-7;
    const Column unknowns = high_parts(unknowns_);
    const auto values_for = [&](const std::vector<Column>& inputs) {
        Evaluation<double> evaluation(model_, inputs, samples_.y.size());
        evaluation.calculate(unknowns, 0);
        return evaluation.values();
    };
    // How much y less the formula changes, if one of the samples doubles
    Column sizes = samples_.rounding;
    for (double& size : sizes) size /= kPrecision;
    if (sizes.empty()) {
        for (const double y : samples_.y) sizes.push_back(std::fabs(y));
    }
    const Column here = values_for(samples_.inputs);
    for (std::size_t j = 0; j < samples_.inputs.size(); ++j) {
        std::vector<Column> inputs = samples_.inputs;
        for (double& x : inputs[j]) x *= 1 + kStep;
        const Column there = values_for(inputs);
        for (std::size_t i = 0; i < sizes.size(); ++i) {
            const double change = std::fabs(there[i] - here[i]) / kStep;
            if (std::isfinite(change)) sizes[i] += change;
        }
    }
    rounding_ = kMostRounding * kPrecision * length_of(sizes) / unit_;
}

Result Result::without_rounding() const {
    Model model = model_;
    std::vector<Wide> unknowns = unknowns_;
    for (std::size_t k = 0; k < unknowns.size(); ++k) {
        if (unknowns[k].high == 0) model.set(k, 0);  // stays 0 when the others change
    }
    Column influences = slopes_.influences();
    std::vector<bool> is_needed(unknowns.size(), false);
    while (true) {
        // Next is the one that is closest to 0 for how well the samples determine it.
        std::size_t next = unknowns.size();
        double least = 1;
        for (std::size_t k = 0; k < unknowns.size(); ++k) {
            const double share = std::fabs(unknowns[k].high) / (influences[k] * rounding_ * unit_);
            if (is_needed[k] || !(share > 0 && share <= least)) continue;
            next = k;
            least = share;
        }
        if (next == unknowns.size()) break;
        Model without = model;
        without.set(next, 0);
        Column close = high_parts(unknowns);
        close[next] = 0;
        Exact others = last_steps(without, samples_, close);
        if (!others.settled || !(std::sqrt(others.sum) <= rest_ + rounding_)) {
            is_needed[next] = true;
            continue;
        }
        model = std::move(without);
        unknowns = std::move(others.unknowns);
        // Those that are left are determined better now.
        influences = Result(model, samples_, unknowns).slopes_.influences();
    }
    return {model_, samples_, std::move(unknowns)};
}

std::vector<std::size_t> Result::without_influence() const {
    std::vector<std::size_t> found;
    for (std::size_t j = 0; j < slopes_.size(); ++j) {
        if (slopes_.length(j).high == 0 && can_change(j, high_parts(unknowns_))) found.push_back(j);
    }
    return found;
}

std::vector<std::size_t> Result::undetermined() const {
    constexpr double kAlmostNothing = 1e-9;
    const Unknowns linear = linear_unknowns(model_);
    const auto may_change = [&](std::size_t j) {
        const double part = std::fabs(unknowns_[j].high) * slopes_.length(j).high / unit_;
        if (part <= rounding_ || slopes_.rest(j) <= kAlmostNothing) return true;
        // If the formula goes through all samples, its slopes can say too little: a b that can be
        // anything below 57 in 10 (1 - e^(-2000/b)) is found at 57, where it begins to matter.
        return is_exact() && !contains(linear, j);
    };
    const Column here = high_parts(unknowns_);
    Column other = here;
    std::vector<std::size_t> found;
    for (std::size_t j = 0; j < slopes_.size(); ++j) {
        if (!may_change(j) || !can_change(j, here)) continue;
        found.push_back(j);
        other[j] = 0;
    }
    if (found.empty()) return found;
    // Others can change with these, if not from here: for k = 0, the c of a e^(k x) + c can.
    for (std::size_t j = 0; j < slopes_.size(); ++j) {
        if (std::ranges::contains(found, j)) continue;
        if (can_change(j, here) || can_change(j, other)) found.push_back(j);
    }
    std::ranges::sort(found);
    return found;
}

// Whether the formula fits just as well with another value of one number, and with the values of
// the others that are best for it. The way to those starts at `start`.
bool Result::can_change(std::size_t unknown, const Column& start) const {
    const double value = unknowns_[unknown].high;
    const auto fits_with = [&](double other) {
        return is_as_good(rest_with(unknown, other, start));
    };
    // Two values have to fit: a single one can be another answer by chance. They are not round, as
    // the formula may have no value where b in a/(x - b) is one of the x.
    if (value != 0) {
        return (fits_with(1.53 * value) && fits_with(1.27 * value)) ||
               (fits_with(0.51 * value) && fits_with(0.76 * value));
    }

    // One that is 0 is changed so much that the formula changes by as much as y is.
    if (const double length = slopes_.length(unknown).high; length > 0 && std::isfinite(length)) {
        const double much = unit_ / length;
        if (fits_with(much) && fits_with(much / 2)) return true;
        if (fits_with(-much) && fits_with(-much / 2)) return true;
    }
    // Where the formula does not change with it, that does not say how much is much. Then it can
    // be anything if all values fit with which the formula can be calculated: the k of 0 e^(k x)
    // can, but not that of cos(k x).
    bool fits = false;
    constexpr int kMostDecades = 40;
    Evaluation<double> evaluation(model_, samples_.inputs, samples_.y.size());
    Column unknowns = high_parts(unknowns_);
    for (int decade = -kMostDecades; decade <= kMostDecades; ++decade) {
        unknowns[unknown] = std::pow(10, decade);
        // Mostly it fits already if the others stay as they are, and this is much faster.
        evaluation.calculate(unknowns, 0);
        Column left = evaluation.values();
        for (std::size_t i = 0; i < left.size(); ++i) left[i] = samples_.y[i] - left[i];
        if (is_as_good(length_of(left) / unit_) || fits_with(unknowns[unknown])) {
            fits = true;
        } else if (std::isfinite(rest_with(unknown, unknowns[unknown], start))) {
            return false;
        }
    }
    return fits;
}

// What is left of y if one number has another value, and the others are the best for it. Infinite
// if the formula has no value then.
double Result::rest_with(std::size_t unknown, double value, const Column& start) const {
    constexpr int kSteps = 50;
    Model model = model_;
    model.set(unknown, value);
    return std::sqrt(Squares(model, samples_).improve(start, kSteps).place.sum);
}

bool Result::is_as_good(double rest) const {
    constexpr double kSame = 1e-9;
    // Where the corner of |x - h| is far away, a h and k are much larger than y and cancel. Then
    // rounding changes what is left.
    double largest = 0;
    for (std::size_t j = 0; j < slopes_.size(); ++j) {
        const double part = std::fabs(unknowns_[j].high) * slopes_.length(j).high / unit_;
        if (std::isfinite(part)) largest = std::max(largest, part);
    }
    const double cancelled = kMostRounding * kPrecision * largest;
    return rest <= rest_ * (1 + kSame) + rounding_ + cancelled;
}

double Result::unexplained() const {
    if (is_exact()) return 0;
    Wide mean{};
    for (const double y : samples_.y) mean = mean + Wide{y};
    mean = mean / Wide{static_cast<double>(samples_.y.size())};
    std::vector<Wide> variation;
    for (const double y : samples_.y) variation.push_back(Wide{y} - mean);
    const double total = length_of(variation).high / unit_;
    if (total <= rounding_) return std::numeric_limits<double>::quiet_NaN();
    return (rest_ / total) * (rest_ / total);
}

}  // namespace calc::stats
