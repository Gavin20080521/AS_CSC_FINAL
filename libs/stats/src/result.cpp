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

Column high_parts(const std::vector<Wide>& numbers) {
    Column high;
    for (const Wide& a : numbers) high.push_back(a.high);
    return high;
}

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
    const Column influences = slopes_.influences();
    Model model = model_;
    std::vector<Wide> unknowns = unknowns_;
    for (std::size_t k = 0; k < unknowns.size(); ++k) {
        const double size = std::fabs(unknowns[k].high);
        if (size == 0 || !(size <= influences[k] * rounding_ * unit_)) continue;
        Model next = model;
        next.set(k, 0);
        Column close = high_parts(unknowns);
        close[k] = 0;
        const Exact others = last_steps(next, samples_, close);
        if (!others.settled || !(std::sqrt(others.sum) <= rest_ + rounding_)) continue;
        model = std::move(next);
        unknowns = others.unknowns;
    }
    return {model_, samples_, std::move(unknowns)};
}

std::vector<std::size_t> Result::undetermined() const {
    constexpr double kAlmostNothing = 1e-9;
    constexpr double kShare = 1e-6;
    for (std::size_t j = 0; j < slopes_.size(); ++j) {
        const double part = std::fabs(unknowns_[j].high) * slopes_.length(j).high / unit_;
        const bool matters = part > rounding_;
        if (matters && slopes_.rest(j) > kAlmostNothing) continue;
        if (!can_change(j)) continue;
        std::vector<std::size_t> found;
        if (matters) {  // the others with which it can change
            const Column shares = slopes_.makeup(j);
            for (std::size_t k = 0; k < j; ++k) {
                if (std::fabs(shares[k]) > kShare) found.push_back(k);
            }
        }
        found.push_back(j);
        return found;
    }
    return {};
}

// Whether the formula fits just as well with another value of one number, and with the values of
// the others that are best for it.
bool Result::can_change(std::size_t unknown) const {
    constexpr int kMostDecades = 40;
    const double value = unknowns_[unknown].high;
    if (value != 0) return fits_with(unknown, 1.5 * value) || fits_with(unknown, 0.5 * value);
    for (int decade = -kMostDecades; decade <= kMostDecades; ++decade) {
        if (!fits_with(unknown, std::pow(10, decade))) return false;
    }
    return true;
}

bool Result::fits_with(std::size_t unknown, double value) const {
    constexpr int kSteps = 50;
    constexpr double kSame = 1e-9;
    Model model = model_;
    model.set(unknown, value);
    Squares squares(model, samples_);
    const Squares::Improved others = squares.improve(high_parts(unknowns_), kSteps);
    // Where the corner of |x - h| is far away, a h and k are much larger than y and cancel. Then
    // rounding changes what is left.
    double largest = 0;
    for (std::size_t j = 0; j < slopes_.size(); ++j) {
        largest = std::max(largest, std::fabs(unknowns_[j].high) * slopes_.length(j).high / unit_);
    }
    const double cancelled = kMostRounding * kPrecision * largest;
    return std::sqrt(others.place.sum) <= rest_ * (1 + kSame) + rounding_ + cancelled;
}

double Result::unexplained() const {
    if (rest_ <= rounding_) return 0;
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
