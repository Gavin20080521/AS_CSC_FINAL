#include "calc/stats/fit.hpp"

#include <algorithm>
#include <cmath>
#include <random>
#include <utility>

#include "centered.hpp"
#include "last_steps.hpp"
#include "nicest.hpp"
#include "orthogonal.hpp"
#include "result.hpp"
#include "search.hpp"
#include "squares.hpp"

namespace calc::stats {
namespace {

using Column = std::vector<double>;

// The places of the samples in the order of their inputs
std::vector<std::size_t> ordered(const Samples& samples) {
    std::vector<std::size_t> order(samples.y.size());
    for (std::size_t i = 0; i < order.size(); ++i) order[i] = i;
    std::ranges::stable_sort(order, [&](std::size_t a, std::size_t b) {
        for (const Column& input : samples.inputs) {
            if (input[a] != input[b]) return input[a] < input[b];
        }
        return false;
    });
    return order;
}

// How many samples there are with different inputs
std::size_t count_different(const Samples& samples, const std::vector<std::size_t>& order) {
    std::size_t count = order.empty() ? 0 : 1;
    for (std::size_t i = 1; i < order.size(); ++i) {
        const auto differs = [&](const Column& input) {
            return input[order[i]] != input[order[i - 1]];
        };
        if (std::ranges::any_of(samples.inputs, differs)) ++count;
    }
    return count;
}

// Enough of the samples for the search, from all of them. Each is taken from its part by chance:
// if they had the same distance, a fast wave would look like a slow one.
Samples some_of(const Samples& samples, const std::vector<std::size_t>& order) {
    constexpr std::size_t kMost = 200;
    const std::size_t count = order.size();
    if (count <= kMost) return samples;
    std::mt19937_64 random(1);  // always the same ones
    Samples some{.inputs = std::vector<Column>(samples.inputs.size())};
    for (std::size_t part = 0; part < kMost; ++part) {
        const std::size_t first = part * count / kMost;
        const std::size_t behind = (part + 1) * count / kMost;
        std::size_t i = first + random() % (behind - first);
        if (part == 0) i = 0;
        if (part + 1 == kMost) i = count - 1;
        for (std::size_t j = 0; j < samples.inputs.size(); ++j) {
            some.inputs[j].push_back(samples.inputs[j][order[i]]);
        }
        some.y.push_back(samples.y[order[i]]);
    }
    return some;
}

// The lowest place, from one that is close to it. The slope of |x - h| jumps at the sample where h
// is, so that the last steps cannot find the lowest h there: it stays where it is.
Exact finish(const Model& model, const Samples& samples, const Column& close) {
    constexpr double kStep = 1e-6;  // changes the formula by this part of y
    constexpr double kEdge = 1e-2;  // next to any other lowest place, the sum changes much less
    Exact exact = last_steps(model, samples, close);
    const auto has_edge = [](const Step& step) { return step.operation == Operation::Abs; };
    if (exact.settled || std::ranges::none_of(model.steps(), has_edge)) return exact;

    Squares squares(model, samples);
    const Squares::Place here = squares.with_slopes(close);
    if (here.slopes.size() < squares.others().size()) return exact;
    const double step = kStep * length_of(samples.y);
    Model next = model;
    for (std::size_t j = 0; j < squares.others().size(); ++j) {
        const std::size_t k = squares.others()[j];
        const auto rises = [&](double sign) {
            Column beside = here.unknowns;
            beside[k] += sign * step / length_of(here.slopes[j]);
            return squares.at(beside).sum - here.sum > kEdge * kStep * std::sqrt(here.sum);
        };
        if (rises(1) && rises(-1)) next.set(k, here.unknowns[k]);
    }
    return last_steps(next, samples, here.unknowns);
}

}  // namespace

std::expected<Fit, NoFit> fit(const Model& model, const Samples& samples) {
    using Reason = NoFit::Reason;
    const std::vector<std::size_t> order = ordered(samples);
    if (order.empty() || count_different(samples, order) < model.unknowns()) {
        return std::unexpected(NoFit{Reason::TooFewSamples});
    }
    Column middle;
    for (const Column& input : samples.inputs) middle.push_back(input[order[order.size() / 2]]);
    const Centered centered(model, linear_unknowns(model), middle);

    constexpr int kManySteps = 200;
    const Samples some = some_of(samples, order);
    std::vector<Squares::Improved> found =
        Search(centered.model(), some, centered.offsets()).best();
    if (some.y.size() < samples.y.size()) {
        Squares squares(centered.model(), samples);
        for (Squares::Improved& f : found) f = squares.improve(f.place.unknowns, kManySteps);
        std::ranges::stable_sort(found, {}, [](const auto& f) { return f.place.sum; });
    }
    if (found.empty() || !std::isfinite(found.front().place.sum)) {
        return std::unexpected(NoFit{Reason::NoValue});
    }

    const Exact exact = finish(centered.model(), samples, found.front().place.unknowns);
    if (!exact.settled) return std::unexpected(NoFit{Reason::NoEnd});
    std::vector<Wide> unknowns = centered.restored(
        Result(centered.model(), samples, exact.unknowns).without_rounding().unknowns());
    // A double has less than 16 digits if it is very close to 0.
    const auto has_digits = [](const Wide& u) { return u.high == 0 || std::isnormal(u.high); };
    if (!std::ranges::all_of(unknowns, has_digits)) {
        return std::unexpected(NoFit{Reason::OutOfRange});
    }
    unknowns = nicest(model, samples, std::move(unknowns));
    const Result result = Result(model, samples, std::move(unknowns)).without_rounding();
    if (!result.has_values()) return std::unexpected(NoFit{Reason::OutOfRange});
    if (std::vector<std::size_t> open = result.undetermined(); !open.empty()) {
        return std::unexpected(NoFit{Reason::Undetermined, std::move(open)});
    }
    Fit best{.unexplained = result.unexplained()};
    for (const Wide& u : result.unknowns()) best.unknowns.push_back(u.high);
    return best;
}

}  // namespace calc::stats
