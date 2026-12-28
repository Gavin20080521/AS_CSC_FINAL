#include "search.hpp"

#include <algorithm>
#include <cmath>
#include <complex>
#include <iterator>
#include <limits>
#include <numbers>
#include <optional>
#include <random>
#include <utility>

namespace calc::stats {
namespace {

constexpr double kPi = std::numbers::pi;
// With more than one number to look for, not all combinations of their starting values can be
// tried.
constexpr std::size_t kMostStarts = 12000;
// More rates of a wave than this are only tried if the samples show such a wave.
constexpr std::size_t kMostRates = 200;
constexpr std::size_t kMostForSizes = 40;  // samples
constexpr double kNear = 1.5;              // to x = 0, in lengths of the range of the samples
// A number can be as small as 10^-this, or as large as 10^this.
constexpr int kMostDecades = 40;

using Column = std::vector<double>;

// The samples with the lowest and the highest value of each input: 2 for each
std::vector<Column> ends_of(const std::vector<Column>& inputs) {
    std::vector<Column> ends(inputs.size());
    for (const Column& input : inputs) {
        const auto [low, high] = std::ranges::minmax_element(input);
        for (const auto place : {low, high}) {
            for (std::size_t j = 0; j < inputs.size(); ++j) {
                ends[j].push_back(inputs[j][static_cast<std::size_t>(place - input.begin())]);
            }
        }
    }
    return ends;
}

// At most so many of the samples, from all of them
Samples some_of(const Samples& samples, std::size_t most) {
    const std::size_t each = (samples.y.size() + most - 1) / most;
    if (each <= 1) return samples;
    Samples some{.inputs = std::vector<Column>(samples.inputs.size())};
    for (std::size_t i = 0; i < samples.y.size(); i += each) {
        for (std::size_t j = 0; j < samples.inputs.size(); ++j) {
            some.inputs[j].push_back(samples.inputs[j][i]);
        }
        some.y.push_back(samples.y[i]);
    }
    return some;
}

Column sorted_without_repeats(Column values) {
    std::ranges::sort(values);
    values.erase(std::ranges::unique(values).begin(), values.end());
    return values;
}

}  // namespace

Search::Search(const Model& model, const Samples& samples,
               const std::vector<Centered::Offset>& offsets)
    : samples_(samples),
      offsets_(offsets),
      squares_(model, samples),
      ends_count_(std::max<std::size_t>(1, 2 * samples.inputs.size())),
      ends_(model, ends_of(samples.inputs), ends_count_),
      few_(model, some_of(samples, kMostForSizes)) {
    find_waves(model);
    find_candidates();
}

void Search::find_waves(const Model& model) {
    for (const Step& step : model.steps()) {
        if (step.operation != Operation::Sin && step.operation != Operation::Cos &&
            step.operation != Operation::Tan) {
            continue;
        }
        for (const std::size_t k : squares_.others()) {
            const auto is_k = [k](const Inside& inside) { return inside.unknown == k; };
            if (!contains(ends_.uses(step.first), k) || std::ranges::any_of(waves_, is_k) ||
                std::ranges::any_of(phases_, is_k)) {
                continue;
            }
            // How far the wave gets from one end of the samples to the other depends on the b of
            // sin(b x + c) and on the T of sin(2 pi x/T), but not on c.
            ends_.calculate(Column(model.unknowns(), 1), only(k));
            const auto [low, high] = std::ranges::minmax(ends_.derivative(step.first, k));
            const double most = std::max(std::fabs(low), std::fabs(high));
            const bool changes = high - low > 1e-9 * most;
            if (changes) {
                const bool is_tangent = step.operation == Operation::Tan;
                waves_.push_back({k, step.first, most / (high - low), is_tangent});
            } else {
                phases_.push_back({k, step.first});
            }
        }
    }
}

double Search::turn(const Inside& wave, const Column& unknowns) {
    ends_.calculate(unknowns, 0);
    const Column angles = ends_.values(wave.angle);
    double largest = 0;
    for (std::size_t i = 0; i + 1 < angles.size(); i += 2) {
        largest = std::max(largest, std::fabs(angles[i + 1] - angles[i]));
    }
    return largest;
}

double Search::most_turn() const {
    std::size_t different = 0;
    for (const Column& input : samples_.inputs) {
        different = std::max(different, sorted_without_repeats(input).size());
    }
    return kPi * static_cast<double>(different);
}

// The values of the b of sin(b x + c) that can be told apart, up to the fastest wave that the
// samples can show.
std::vector<Search::Rate> Search::rates(const Inside& wave) {
    const bool alone = squares_.others().size() == 1;
    const double step = alone ? kPi / 8 : kPi / 2;
    const double most = most_turn();
    Column unknowns(squares_.others().size() + squares_.linear().size(), 1);
    const auto turn_for = [&](double value) {
        unknowns[wave.unknown] = value;
        return turn(wave, unknowns);
    };
    constexpr int kPerDecade = 4;
    std::vector<Rate> found;
    Rate here;
    for (int i = -kMostDecades * kPerDecade; i <= kMostDecades * kPerDecade; ++i) {
        const double value = std::pow(10, static_cast<double>(i) / kPerDecade);
        const Rate there{turn_for(value), value};
        if (here.turn > 0 && there.turn > 0 && std::isfinite(here.turn) &&
            std::isfinite(there.turn) && here.turn != there.turn) {
            // The turn is a power of the value, or nearly, between two values that are close.
            const double low = std::min(here.turn, there.turn);
            const double high = std::min(std::max(here.turn, there.turn), most);
            const double power =
                std::log(there.value / here.value) / std::log(there.turn / here.turn);
            for (double n = std::ceil(low / step - 0.5); (n + 0.5) * step < high; ++n) {
                const double turn = (n + 0.5) * step;
                found.push_back({turn, here.value * std::pow(turn / here.turn, power), power});
            }
        }
        here = there;
    }
    std::ranges::stable_sort(found, {}, &Rate::turn);
    if (found.size() > kMostRates) found = strongest(found, wave, step);
    const bool is_near = wave.distance < kNear && !wave.is_tangent;
    return alone && !is_near ? placed(found, wave, step) : found;
}

// Of many rates, those up to 5 whole turns and those of the waves that the samples show best. With
// 10000 samples there are 20000 rates, and the search would take minutes.
std::vector<Search::Rate> Search::strongest(const std::vector<Rate>& rates, const Inside& wave,
                                            double step) {
    const std::ptrdiff_t first = std::lround(10 * kPi / step);
    constexpr std::size_t kPeaks = 40;
    // Where each sample is between the ends of the wave
    Column unknowns(squares_.others().size() + squares_.linear().size(), 1);
    unknowns[wave.unknown] = rates[0].value;
    squares_.at(unknowns);
    const Column angles = squares_.values(wave.angle);
    double mean = 0;
    for (const double y : samples_.y) mean += y / static_cast<double>(samples_.y.size());
    std::vector<std::complex<double>> waves;
    std::vector<std::complex<double>> steps;
    for (std::size_t i = 0; i < angles.size(); ++i) {
        const double place = (angles[i] - angles[0]) / rates[0].turn;
        waves.push_back((samples_.y[i] - mean) * std::polar(1.0, rates[0].turn * place));
        steps.push_back(std::polar(1.0, (rates[1].turn - rates[0].turn) * place));
    }
    std::vector<double> strengths;
    for (std::size_t r = 0; r < rates.size(); ++r) {
        std::complex<double> sum = 0;
        for (std::size_t i = 0; i < waves.size(); ++i) {
            sum += waves[i];
            waves[i] *= steps[i];
        }
        strengths.push_back(std::norm(sum));
    }
    std::vector<std::size_t> peaks;
    for (auto r = static_cast<std::size_t>(first); r + 1 < rates.size(); ++r) {
        if (strengths[r] >= strengths[r - 1] && strengths[r] >= strengths[r + 1])
            peaks.push_back(r);
    }
    std::ranges::stable_sort(peaks, std::ranges::greater{},
                             [&](std::size_t r) { return strengths[r]; });
    if (peaks.size() > kPeaks) peaks.resize(kPeaks);
    std::vector<Rate> chosen(rates.begin(), rates.begin() + first);
    for (const std::size_t r : peaks) {
        chosen.insert(chosen.end(), rates.begin() + static_cast<std::ptrdiff_t>(r) - 1,
                      rates.begin() + static_cast<std::ptrdiff_t>(r) + 2);
    }
    return chosen;
}

// Without a c, the b of sin(b x) also says where the wave is. If the samples are far away from
// x = 0, its place changes much faster with b than the turn does, so there has to be a value for
// each place. Those are many, so this takes only the best of the rates: at each of them, the wave
// can be at any place within one more turn of the angle. And a tangent goes to infinity between
// two samples, so these say very exactly where it is.
std::vector<Search::Rate> Search::placed(const std::vector<Rate>& rates, const Inside& wave,
                                         double step) {
    constexpr int kWholeTurn = 16;  // steps
    constexpr std::size_t kBest = 20;
    constexpr double kMostWork = 100000;  // samples for each of the best
    const auto count = static_cast<double>(samples_.y.size());
    // Three places between two samples
    const auto places = [&](const Rate& rate) {
        return wave.is_tangent ? std::max(1.0, 3 * count * step / rate.turn) : 1;
    };
    const auto parts_of = [&](const Rate& rate) {
        const double most = std::max(1.0, kMostWork / count);
        return static_cast<int>(std::ceil(std::min(wave.distance * places(rate), most)));
    };
    const auto part_of = [&](const Rate& rate, int part) {
        const double turn = rate.turn + ((part + 0.5) / parts_of(rate) - 0.5) * step;
        return Rate{turn, rate.value * std::pow(turn / rate.turn, rate.power), rate.power};
    };

    Column unknowns(1 + squares_.linear().size(), 1);
    std::vector<std::pair<double, Rate>> best;
    for (const Rate& rate : rates) {
        double least = std::numeric_limits<double>::infinity();
        const int parts = parts_of(rate);
        const int tries = std::min(parts, static_cast<int>(kWholeTurn * places(rate)));
        for (int part = (parts - tries) / 2; part < (parts + tries) / 2; ++part) {
            unknowns[wave.unknown] = part_of(rate, part).value;
            least = std::min(least, squares_.at(unknowns).sum);
        }
        best.emplace_back(least, rate);
    }
    std::ranges::stable_sort(best, {}, &std::pair<double, Rate>::first);
    if (best.size() > kBest) best.resize(kBest);
    std::vector<Rate> found;
    for (const auto& [sum, rate] : best) {
        const int parts = parts_of(rate);
        for (int part = 0; part < parts; ++part) found.push_back(part_of(rate, part));
    }
    return found;
}

void Search::find_candidates() {
    using Kind = Candidate::Kind;
    const std::vector<std::size_t>& others = squares_.others();
    // Something typical for each number, so that the sizes of another can be found. For some of
    // them it is found that way first.
    std::vector<std::optional<Candidate>> typical;
    std::vector<bool> has_sizes;
    for (const std::size_t k : others) {
        const auto is_it = [k](const auto& other) { return other.unknown == k; };
        std::vector<Candidate>& found = candidates_.emplace_back();
        std::optional<Candidate>& known = typical.emplace_back();
        has_sizes.push_back(false);
        if (const auto wave = std::ranges::find_if(waves_, is_it); wave != waves_.end()) {
            for (const Rate& rate : rates(*wave)) found.push_back({Kind::Value, rate.value});
            if (!found.empty()) known = found[std::min<std::size_t>(4, found.size() - 1)];
        } else if (std::ranges::any_of(phases_, is_it)) {
            for (int i = 0; i < 8; ++i) found.push_back({Kind::Shift, i * kPi / 4});
            known = found.front();
        } else {
            has_sizes.back() = true;
            const auto offset = std::ranges::find_if(offsets_, is_it);
            if (offset == offsets_.end()) continue;
            found = places(*offset);
            known = {Kind::Place, -0.3};
        }
    }
    constexpr int kTimes = 2;  // the sizes of one depend on those of the others
    std::vector<Column> values(others.size());
    for (int time = 0; time < kTimes; ++time) {
        for (std::size_t j = 0; j < others.size(); ++j) {
            if (!has_sizes[j]) continue;
            // As long as nothing is known about another number, it is 1, or nothing, or endless.
            for (const double unknown :
                 {1.0, std::pow(10, -kMostDecades), std::pow(10, kMostDecades)}) {
                std::vector<Candidate> chosen;
                bool all_known = true;
                for (std::size_t i = 0; i < others.size(); ++i) {
                    chosen.push_back(typical[i].value_or(Candidate{Kind::Value, unknown}));
                    if (i != j && !typical[i]) all_known = false;
                }
                const Sizes found = sizes(j, std::move(chosen));
                if (found.values.empty() && !all_known) continue;
                values[j].insert(values[j].end(), found.values.begin(), found.values.end());
                const bool is_place = typical[j] && typical[j]->kind == Kind::Place;
                if (!found.values.empty() && !is_place) typical[j] = {Kind::Value, found.best};
                break;
            }
        }
    }
    for (std::size_t j = 0; j < others.size(); ++j) {
        for (const double value : sorted_without_repeats(values[j])) {
            candidates_[j].push_back({Kind::Value, value});
        }
        if (candidates_[j].empty()) candidates_[j].push_back({Kind::Value, 1});  // none matters
    }
}

// The sizes that matter for one of the others, while the rest are typical: a smaller number is as
// good as 0, and a larger one changes nothing any more, or does not fit at all. They depend on the
// units: the R of e^(-t/(R C)) is 10^6 if C is 10^-6.
Search::Sizes Search::sizes(std::size_t j, std::vector<Candidate> chosen) {
    constexpr int kPerDecade = 2;
    constexpr double kChange = 1e-6;    // of the sum of squares, relative to it
    constexpr double kMostWorse = 1e4;  // than the best one
    // A step this small changes much less, unless the change is nothing but rounding.
    constexpr double kSmallStep = 1e-7;
    constexpr double kMostRounding = 1e-2;

    const auto sum_for = [&](double value) {
        chosen[j] = {Candidate::Kind::Value, value};
        return few_.at(start(chosen)).sum;
    };
    const std::size_t others = squares_.others().size();
    const int more = others <= 2 ? 3 : 1;  // starting values for each step
    double best = std::numeric_limits<double>::infinity();
    Sizes found;
    for (const double sign : {1.0, -1.0}) {
        const auto value_at = [sign](int i) {
            return sign * std::pow(10, static_cast<double>(i) / kPerDecade);
        };
        constexpr int kEnd = kMostDecades * kPerDecade;
        Column sums;
        for (int i = -kEnd; i <= kEnd; ++i) {
            sums.push_back(sum_for(value_at(i)));
        }
        const double most = std::max(kMostWorse * std::ranges::min(sums), 4 * squares_.nothing());
        for (int i = -kEnd; i < kEnd; ++i) {
            const double here = sums[static_cast<std::size_t>(i + kEnd)];
            const double there = sums[static_cast<std::size_t>(i + kEnd + 1)];
            const double low = std::min(here, there);
            const double high = std::max(here, there);
            if (!(low <= most) || std::isinf(low) || high - low <= kChange * high) continue;
            if (std::isfinite(high)) {
                const double beside = sum_for(value_at(i) * (1 + kSmallStep));
                if (std::fabs(beside - here) > kMostRounding * (high - low)) continue;
            }
            for (int part = 0; part < more; ++part) {
                found.values.push_back(value_at(i) *
                                       std::pow(10, static_cast<double>(part) / more / kPerDecade));
            }
            found.values.push_back(value_at(i + 1));
            if (low < best) {
                best = low;
                found.best = here < there ? value_at(i) : value_at(i + 1);
            }
        }
    }
    return found;
}

// Where the h of x - h can be: between the samples, and next to them for √(x + b) and 1/(x + b).
std::vector<Search::Candidate> Search::places(const Centered::Offset& offset) {
    const bool alone = squares_.others().size() == 1;
    std::vector<Candidate> found;
    const auto place = [&found](double number) {
        found.push_back({Candidate::Kind::Place, number});
    };
    const int inside = alone ? 24 : 12;
    for (int i = 0; i <= inside; ++i) place(static_cast<double>(i) / inside);
    for (double beside = alone ? 1e-6 : 1e-3; beside < 200; beside *= std::sqrt(10)) {
        place(-beside);
        place(1 + beside);
    }
    if (!alone) return found;
    // |x - h| can have a valley between any two samples, or an edge at one of them. Beside a sample
    // it goes down into such a valley, even if there is a deeper one on the other side.
    squares_.at(Column(1 + squares_.linear().size(), 1));
    const Column values = sorted_without_repeats(squares_.values(offset.other));
    const double range = values.back() - values.front();
    const std::size_t each = std::max<std::size_t>(1, values.size() / 100);
    for (std::size_t i = 0; i + each < values.size(); i += each) {
        for (const double part : {0.0, 0.001, 0.2, 0.5, 0.8, 0.999}) {
            const double value = values[i] + part * (values[i + each] - values[i]);
            place((value - values.front()) / range);
        }
    }
    return found;
}

// The unknown numbers for one candidate of each of the others
Column Search::start(const std::vector<Candidate>& chosen) {
    const std::vector<std::size_t>& others = squares_.others();
    Column unknowns(others.size() + squares_.linear().size(), 0);
    const auto candidate = [&](std::size_t unknown) -> const Candidate* {
        const auto place = std::ranges::find(others, unknown);
        if (place == others.end()) return nullptr;
        return &chosen[static_cast<std::size_t>(place - others.begin())];
    };
    for (std::size_t j = 0; j < others.size(); ++j) {
        if (chosen[j].kind == Candidate::Kind::Value) unknowns[others[j]] = chosen[j].number;
    }
    for (const Centered::Offset& offset : offsets_) {
        const Candidate* const here = candidate(offset.unknown);
        if (here == nullptr || here->kind != Candidate::Kind::Place) continue;
        ends_.calculate(unknowns, 0);
        const auto [low, high] = std::ranges::minmax(ends_.values(offset.other));
        unknowns[offset.unknown] = offset.zero * (low + here->number * (high - low));
    }
    for (const Inside& phase : phases_) {
        const Candidate* const here = candidate(phase.unknown);
        if (here == nullptr) continue;
        double& value = unknowns[phase.unknown];
        ends_.calculate(unknowns, 0);
        const double before = ends_.values(phase.angle).front();
        value = 1;
        ends_.calculate(unknowns, 0);
        const double after = ends_.values(phase.angle).front();
        const double shift = here->number / (after - before);
        value = std::isfinite(shift) ? shift : 0;
    }
    return unknowns;
}

std::vector<Column> Search::starts_for_one() {
    const std::size_t unknown = squares_.others().front();
    std::vector<Column> starts;
    for (const Candidate& candidate : candidates_.front()) starts.push_back(start({candidate}));
    std::ranges::stable_sort(starts, {}, [unknown](const Column& s) { return s[unknown]; });
    return starts;
}

// The lowest place between two others, with only one number to look for: by golden sections.
Column Search::bottom(Column before, Column after) {
    constexpr double kGolden = std::numbers::phi - 1;
    constexpr int kSteps = 16;  // to 1/2000 of the distance
    const std::size_t unknown = squares_.others().front();
    const auto between = [&](double part) {
        Column place = before;
        place[unknown] += part * (after[unknown] - before[unknown]);
        return place;
    };
    double low = 0;
    double high = 1;
    double first = squares_.at(between(1 - kGolden)).sum;
    double second = squares_.at(between(kGolden)).sum;
    for (int step = 0; step < kSteps; ++step) {
        const double range = high - low;
        if (first <= second) {
            high = low + kGolden * range;
            second = first;
            first = squares_.at(between(low + (1 - kGolden) * (high - low))).sum;
        } else {
            low = high - kGolden * range;
            first = second;
            second = squares_.at(between(low + kGolden * (high - low))).sum;
        }
    }
    return between((low + high) / 2);
}

std::vector<Column> Search::starts_for_many() {
    const std::vector<std::vector<Candidate>>& lists = candidates_;
    double combinations = 1;
    for (const std::vector<Candidate>& list : lists) {
        combinations *= static_cast<double>(list.size());
    }
    std::vector<Column> starts;
    if (combinations == 0) return starts;
    std::vector<Candidate> chosen(lists.size());
    if (combinations <= static_cast<double>(kMostStarts)) {
        for (std::size_t code = 0; code < static_cast<std::size_t>(combinations); ++code) {
            std::size_t left = code;
            for (std::size_t j = 0; j < lists.size(); ++j) {
                chosen[j] = lists[j][left % lists[j].size()];
                left /= lists[j].size();
            }
            starts.push_back(start(chosen));
        }
        return starts;
    }
    std::mt19937_64 random(1);  // always the same ones
    for (std::size_t i = 0; i < kMostStarts; ++i) {
        for (std::size_t j = 0; j < lists.size(); ++j) {
            chosen[j] = lists[j][random() % lists[j].size()];
        }
        starts.push_back(start(chosen));
    }
    return starts;
}

std::vector<Squares::Improved> Search::best() {
    std::vector<Squares::Improved> found;
    if (squares_.others().empty()) {
        Squares::Place place = squares_.at(Column(squares_.linear().size(), 0));
        if (std::isfinite(place.sum)) found.push_back({std::move(place), true});
        return found;
    }

    struct Tried {
        double sum = 0;
        Column unknowns;
    };
    const bool alone = squares_.others().size() == 1;
    std::vector<Tried> tried;
    for (Column& start : alone ? starts_for_one() : starts_for_many()) {
        const double sum = squares_.at(start).sum;
        tried.push_back({sum, std::move(start)});
    }
    if (alone) {  // the bottom of each valley
        struct Low {
            std::size_t place = 0;
            std::size_t flat_from = 0;
        };
        std::vector<Low> lows;
        const auto before = [](std::size_t i) { return i == 0 ? i : i - 1; };
        const auto after = [&](std::size_t i) { return i + 1 == tried.size() ? i : i + 1; };
        std::size_t flat_from = 0;
        for (std::size_t i = 0; i < tried.size(); ++i) {
            if (tried[i].sum != tried[flat_from].sum) flat_from = i;
            const double left = tried[before(i)].sum;
            const double right = tried[after(i)].sum;
            if (left < tried[i].sum || right < tried[i].sum) continue;
            const bool is_flat = left == tried[i].sum && right == tried[i].sum;
            if (!is_flat || i + 1 == tried.size()) lows.push_back({i, flat_from});
        }
        constexpr std::size_t kMostValleys = 400;
        std::ranges::stable_sort(lows, {}, [&](const Low& low) { return tried[low.place].sum; });
        if (lows.size() > kMostValleys) lows.resize(kMostValleys);
        std::vector<Tried> valleys;
        for (const Low& low : lows) {
            const Tried& here = tried[low.place];
            // On both sides: with |x - h|, there can be a hill between two valleys at each sample.
            bool is_lowest = true;
            for (const std::size_t side : {before(low.place), after(low.place)}) {
                Squares::Place lowest =
                    squares_.with_slopes(bottom(tried[side].unknowns, here.unknowns));
                if (!(lowest.sum < here.sum)) continue;
                valleys.push_back({lowest.sum, std::move(lowest.unknowns)});
                is_lowest = false;
            }
            if (is_lowest) valleys.push_back(here);
            // Not only the end of a flat part: there, the slope of √(x + b) can be infinite.
            if (is_lowest && low.place > low.flat_from) {
                valleys.push_back(tried[(low.flat_from + low.place) / 2]);
            }
        }
        tried = std::move(valleys);
    }
    std::erase_if(tried, [](const Tried& t) { return !std::isfinite(t.sum); });
    std::ranges::stable_sort(tried, {}, &Tried::sum);

    // Some steps downhill for the best ones, and more for the best of those. A wave has a valley
    // for each of its rates, so the best starts of 20 rates are among them.
    constexpr std::size_t kMostImproved = 40;
    constexpr std::size_t kMostFinished = 4;
    constexpr int kSomeSteps = 12;
    constexpr int kManySteps = 200;
    // Of those that fit equally well, one next to which nothing is better: not √(x + b) at its end.
    const auto by_sum = [](const Squares::Improved& improved) {
        return std::pair(improved.place.sum, !improved.settled);
    };
    std::vector<const Tried*> chosen;
    const auto choose = [&](std::size_t most, const auto& is_wanted) {
        for (const Tried& t : tried) {
            if (chosen.size() >= most) break;
            if (std::ranges::contains(chosen, &t) || !is_wanted(t)) continue;
            // at() does not see if only rounding makes it fit so well, as in (k x + 10^16) - 10^16.
            if (std::isfinite(squares_.with_slopes(t.unknowns).sum)) chosen.push_back(&t);
        }
    };
    choose(kMostImproved / 2, [&](const Tried& t) {
        return std::ranges::none_of(chosen, [&](const Tried* other) {
            return std::ranges::all_of(waves_, [&](const Inside& wave) {
                return t.unknowns[wave.unknown] == other->unknowns[wave.unknown];
            });
        });
    });
    choose(kMostImproved, [](const Tried&) { return true; });
    std::vector<Squares::Improved> improved;
    for (const Tried* t : chosen) {
        Squares::Improved next = squares_.improve(t->unknowns, kSomeSteps);
        if (std::isfinite(next.place.sum)) improved.push_back(std::move(next));
    }
    std::ranges::stable_sort(improved, {}, by_sum);

    // Between samples with the same distance, a fast wave can do as many whole turns more as it
    // likes. So of those that fit equally well, it is the slowest one; and one that is faster than
    // the samples can show is nothing but chance.
    const auto turns = [this](const Squares::Improved& i) {
        double all = 0;
        for (const Inside& wave : waves_) all += turn(wave, i.place.unknowns);
        return all;
    };
    const double most = most_turn();
    const auto is_too_fast = [&](const Squares::Improved& i) {
        return std::ranges::any_of(
            waves_, [&](const Inside& wave) { return turn(wave, i.place.unknowns) > most; });
    };
    if (!std::ranges::all_of(improved, is_too_fast)) std::erase_if(improved, is_too_fast);
    constexpr double kSame = 1e-9;
    constexpr double kRounding = 1e-20;
    for (const Squares::Improved& i : improved) {
        // Many of them end in the same valley.
        const auto same = std::ranges::find_if(found, [&](const Squares::Improved& f) {
            return i.place.sum - f.place.sum <=
                   kSame * f.place.sum + kRounding * squares_.nothing();
        });
        if (same == found.end() && found.size() == kMostFinished) break;
        if (same != found.end() && turns(i) >= (1 - kSame) * turns(*same)) continue;
        Squares::Improved next = i.settled ? i : squares_.improve(i.place.unknowns, kManySteps);
        if (is_too_fast(next)) next = i;
        if (same == found.end()) {
            found.push_back(std::move(next));
        } else {
            *same = std::move(next);
        }
    }
    std::ranges::stable_sort(found, {}, by_sum);
    return found;
}

}  // namespace calc::stats
