#include "last_steps.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

#include "orthogonal.hpp"

namespace calc::stats {
namespace {

using Column = std::vector<double>;
using WideColumn = std::vector<Wide>;

Column high_parts(const WideColumn& column) {
    Column high;
    for (const Wide& a : column) high.push_back(a.high);
    return high;
}

// The formula is curved: how it changes with one unknown number depends on the others. This is what
// that adds to the change of the slopes of the sum of squares: the second derivatives by j and k,
// times what the formula leaves, added up for all samples.
std::vector<Column> curvatures(Evaluation<Wide>& evaluation, const WideColumn& unknowns,
                               const WideColumn& rest, const Column& sizes, Unknowns all) {
    constexpr double kStep = 1e-6;
    const std::size_t count = unknowns.size();
    std::vector<Column> found(count, Column(count, 0));
    for (std::size_t k = 0; k < count; ++k) {
        WideColumn sums(count, Wide{});
        for (const double sign : {1.0, -1.0}) {
            WideColumn beside = unknowns;
            beside[k] = beside[k] + Wide{sign * kStep * sizes[k]};
            evaluation.calculate(beside, all);
            for (std::size_t j = 0; j < count; ++j) {
                sums[j] = sums[j] + Wide{sign} * dot_product(evaluation.derivative(j), rest);
            }
        }
        for (std::size_t j = 0; j < count; ++j) {
            const double curved = sums[j].high / (2 * kStep * sizes[k]);
            found[k][j] = std::isfinite(curved) ? curved : 0;
        }
    }
    return found;
}

}  // namespace

Exact last_steps(const Model& model, const Samples& samples, const Column& close) {
    constexpr int kMostSteps = 30;
    constexpr double kNothing = 1e-26;  // a change of the formula by this part of y
    constexpr double kSettled = 1e-12;
    const std::size_t count = close.size();
    const Unknowns all = all_of(count);
    Evaluation<Wide> evaluation(model, samples.inputs, samples.y.size());
    const double length_of_y = length_of(samples.y);
    const double size_of_y = length_of_y > 0 ? length_of_y : 1;

    Exact best{.sum = INFINITY};
    WideColumn unknowns;
    for (const double a : close) unknowns.push_back(Wide{a});
    std::vector<Column> curved;
    double before = INFINITY;  // how much the last step changed the formula, as a part of y
    for (int step = 0; step < kMostSteps; ++step) {
        evaluation.calculate(unknowns, all);
        WideColumn rest = evaluation.values();
        for (std::size_t i = 0; i < rest.size(); ++i) rest[i] = Wide{samples.y[i]} - rest[i];
        const double length_of_rest = length_of(rest).high / size_of_y;
        const double sum = length_of_rest * length_of_rest;
        if (!(sum <= best.sum * (1 + 1e-9))) break;  // it leads away, or there is no value
        best.unknowns = unknowns;
        best.sum = sum;
        best.settled = before < kSettled || count == 0;
        if (before <= kNothing || count == 0) break;

        // The change for which the slopes of the sum of squares are 0 (Newton)
        Orthogonal<Wide> slopes;
        Column sizes;  // that change the formula as much as y
        for (std::size_t j = 0; j < count; ++j) {
            slopes.add(evaluation.derivative(j));
            const double length = slopes.length(j).high;
            sizes.push_back(length > 0 ? size_of_y / length : 1);
        }
        const WideColumn whole_rest = rest;
        const Column wanted = high_parts(slopes.take_out(rest));
        if (step == 0) curved = curvatures(evaluation, unknowns, whole_rest, sizes, all);
        std::vector<Column> inverse;
        for (std::size_t k = 0; k < count; ++k) {
            WideColumn unit(count, Wide{});
            unit[k] = Wide{1};
            inverse.push_back(high_parts(slopes.combine(unit)));
        }
        Orthogonal<double> system;
        for (std::size_t k = 0; k < count; ++k) {
            Column with(count, 0);
            for (std::size_t j = 0; j < count; ++j) with[j] = dot_product(curved[j], inverse[k]);
            Column column(count, 0);
            for (std::size_t j = 0; j < count; ++j) {
                column[j] = (j == k ? 1 : 0) - dot_product(inverse[j], with);
            }
            system.add(std::move(column));
        }
        Column rest_of_system = wanted;
        const Column steps = system.combine(system.take_out(rest_of_system));
        double change = 0;
        for (std::size_t j = 0; j < count; ++j) {
            double by = 0;
            for (std::size_t k = 0; k < count; ++k) by += steps[k] * inverse[k][j];
            unknowns[j] = unknowns[j] + Wide{by};
            change = std::max(change, std::fabs(by) / sizes[j]);
        }
        before = change;
    }
    return best;
}

}  // namespace calc::stats
