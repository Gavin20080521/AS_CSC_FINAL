#include "interchangeable.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <random>

#include "evaluation.hpp"
#include "orthogonal.hpp"

namespace calc::stats {
namespace {

using Column = std::vector<double>;

// Values by chance for the unknown numbers of a formula, but always the same ones. With them, its
// parts are about as large as y, or as 1: then an angle such as b x is one too, however small y is.
class Places {
  public:
    Places(const Centered& centered, const Samples& samples)
        : offsets_(centered.offsets()),
          count_(centered.model().unknowns()),
          length_of_y_(length_of(samples.y)),
          length_of_ones_(std::sqrt(static_cast<double>(samples.y.size()))),
          evaluation_(centered.model(), samples.inputs, samples.y.size()) {}

    std::vector<Wide> next() {
        constexpr std::array kDecades{0.001, 0.03, 0.3, 1.0, 3.0, 6.0};
        const double decades = kDecades[tries_++ % kDecades.size()];
        const double length = random_() % 2 == 0 ? length_of_y_ : length_of_ones_;
        Column place(count_, 0);
        const auto is_offset = [&](std::size_t k) {
            return std::ranges::contains(offsets_, k, &Centered::Offset::unknown);
        };
        for (std::size_t k = 0; k < count_; ++k) {
            if (is_offset(k)) continue;
            evaluation_.calculate(place, only(k));
            const double size = length / length_of(evaluation_.derivative(k));
            place[k] = (std::isnormal(size) ? size : 1) * std::pow(10, between(-decades, decades));
            if (random_() % 4 == 0) place[k] = -place[k];
        }
        // The h of x - h is between the samples, or beside them.
        for (const Centered::Offset& offset : offsets_) {
            evaluation_.calculate(place, 0);
            const auto [low, high] = std::ranges::minmax(evaluation_.values(offset.other));
            const double size = high > low ? high - low : 1;
            place[offset.unknown] = offset.zero * (low + size * between(-1, 2));
        }
        std::vector<Wide> wide;
        for (const double u : place) wide.push_back(Wide{u});
        return wide;
    }

  private:
    double between(double low, double high) {
        return low + (high - low) * static_cast<double>(random_() >> 11) * 0x1p-53;
    }

    std::vector<Centered::Offset> offsets_;
    std::size_t count_;
    double length_of_y_;
    double length_of_ones_;
    Evaluation<double> evaluation_;
    std::mt19937_64 random_{1};
    std::size_t tries_ = 0;
};

// How the formula changes with each of its numbers. Fewer columns if it does not change with one,
// or has no value, or if something is so large or small that digits get lost.
Orthogonal<Wide> slopes_at(const std::vector<Wide>& unknowns, Evaluation<Wide>& evaluation) {
    constexpr double kLarge = 1e100;
    Orthogonal<Wide> slopes;
    if (!std::ranges::all_of(unknowns, [](Wide u) { return std::isnormal(u.high); })) return slopes;
    evaluation.calculate(unknowns, all_of(unknowns.size()));
    for (std::size_t k = 0; k < unknowns.size(); ++k) {
        std::vector<Wide> slope = evaluation.derivative(k);
        const double length = length_of(slope).high;
        if (!(length > 1 / kLarge && length < kLarge)) break;
        slopes.add(std::move(slope));
    }
    return slopes;
}

}  // namespace

// If some numbers are interchangeable, how the formula changes with one of them is made up of how
// it changes with the others, and that is so for all values of the numbers. At a single place it
// can be so by chance, so this looks at many others if it is so for `found`.
std::vector<std::size_t> interchangeable(const Model& model, const Centered& centered,
                                         const Samples& samples, const std::vector<Wide>& found) {
    constexpr int kPlaces = 40;  // where the formula has a value
    constexpr int kMostTries = 1000;
    constexpr double kNothing = 1e-24;  // of the 30 digits, the others are only rounding

    const std::size_t count = found.size();
    Evaluation<Wide> evaluation(model, samples.inputs, samples.y.size());
    Places others(centered, samples);
    std::size_t most = 0;  // of the numbers that change the formula each in its own way
    std::vector<bool> is_open(count, false);
    int places = 0;
    for (int tries = 0; tries <= kMostTries && places < kPlaces; ++tries) {
        const std::vector<Wide> unknowns = tries == 0 ? found : others.next();
        const Orthogonal<Wide> slopes = slopes_at(centered.restored(unknowns), evaluation);
        if (slopes.size() < count) continue;
        std::vector<std::size_t> made_up;
        double least = 1;  // of the rests: where columns are almost the same, rounding counts more
        for (std::size_t k = 0; k < count; ++k) {
            const double rest = slopes.rest(k);
            if (rest * least <= kNothing) {
                made_up.push_back(k);
            } else {
                least = std::min(least, rest);
            }
        }
        if (made_up.empty()) return {};
        if (tries == 0) continue;
        ++places;
        if (count - made_up.size() < most) continue;
        if (count - made_up.size() > most) is_open.assign(count, false);
        most = count - made_up.size();
        for (const std::size_t k : made_up) {
            const Column shares = slopes.makeup(k);
            for (std::size_t j = 0; j < k; ++j) {
                if (std::fabs(shares[j]) * least > kNothing) is_open[j] = true;
            }
            is_open[k] = true;
        }
    }
    std::vector<std::size_t> open;
    for (std::size_t k = 0; k < count; ++k) {
        if (places == kPlaces && is_open[k]) open.push_back(k);
    }
    return open;
}

}  // namespace calc::stats
