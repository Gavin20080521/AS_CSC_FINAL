#include "calc/sheet/integral.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <format>
#include <functional>
#include <limits>
#include <numbers>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "calc/sheet/exact.hpp"
#include "calc/sheet/near.hpp"
#include "calc/sheet/places.hpp"

namespace calc::sheet {
namespace {

constexpr double kNoValue = std::numeric_limits<double>::quiet_NaN();
constexpr double kInfinity = std::numeric_limits<double>::infinity();
constexpr double kEpsilon = std::numeric_limits<double>::epsilon();

constexpr const char* kInfinite = "This integral is infinite";
constexpr const char* kInaccurate = "This integral cannot be calculated accurately";

// The first look at the curve: its values at kSamples + 1 places at equal distances.
constexpr int kSamples = 1000;
// More halvings than any interval needs to reach the last digit of x: the loops stop there.
constexpr int kHalvings = 2200;
// The curve is cut at most at this many jumps, and at this many highest and lowest points.
constexpr std::size_t kMostJumps = 200;
constexpr std::size_t kMostTops = 200;
// With more zeros, it is not cut at them, and its area is not known.
constexpr std::size_t kMostZeros = 1000;
// The quadrature of a piece doubles its values at each level, up to 2 * 7 * 2^8 of them.
constexpr int kLeastLevel = 3;
// The nodes are for t up to this: next to a pole, as for x^-0.999 at 0, they still matter at t
// = 10.
constexpr double kLastNode = 12;
constexpr int kMostLevel = 8;
// The levels of a piece stop when its error is at most this times the integral of |f| over it.
constexpr double kTolerance = 1e-14;
// The error is an estimate, which is too small if a part of the curve settles more slowly than the
// rest. It is taken to be at least this times what the last level changed.
constexpr double kLeastOfChange = 0.01;
// The pieces with the largest errors are cut in half until the error is at most this times the
// integral, or until that was in vain this often in a row. (Once does not say much: the error of
// the whole piece can be too small by luck.)
constexpr double kAim = 1e-12;
constexpr int kMostInVain = 3;
// The sheet shows 10 digits: the error must be smaller than this times the integral.
constexpr double kShownDigits = 1e-11;
// Each value of the curve can be wrong in its last digits, so the integral over a piece can be
// wrong by this times the integral of |f| over it.
constexpr double kNoise = 16 * kEpsilon;
// Where the curve goes like s^power at an end, with power at most this, it is infinite: 1/x.
constexpr double kMostPower = -1 + 1e-3;
// With a power below this, much of the integral can be next to the end: ∫(x^-0.9, 0, 1) is 10, and
// 1 of that is between 0 and 10^-10.
constexpr double kPole = -0.1;
// A very long piece, as from 0 to 10^99, is cut at distances from its ends that shrink by this
// factor. The quadrature finds the shape of the curve next to an end only down to about 10^-10 of
// the length of the piece.
constexpr double kShrink = 1e-5;

// 1 - tanh(π/2 sinh(t)), the distance of the node for t from the end of [-1, 1], without the
// rounding of 1 - tanh: it is 10^-300 for t = 6.
double distance_at(double t) { return 2 / (std::exp(std::numbers::pi * std::sinh(t)) + 1); }

// The weight of that node: the derivative of tanh(π/2 sinh(t)), written with the distance r so
// that it never overflows.
double weight_at(double t, double r) { return std::numbers::pi / 2 * std::cosh(t) * r * (2 - r); }

// How the curve behaves next to an end of a piece: like c·s^power, where s is the distance from
// the end. Known from three values with the same sign, at distances s, 100 s and 10^4 s.
struct End {
    bool known = false;
    double power = 0;
    double drift = 0;         // how much the power changes, for each factor e in the distance
    double value = kNoValue;  // at `distance` from the end
    double distance = 0;
    double least = 0;    // nearer to the end than this, the values have lost their digits
    double unknown = 0;  // the integral over a part next to the end where they have too
    Place kind = Place::Itself;

    bool is_pole() const { return known && power < kPole; }
    bool is_infinite() const { return known && power <= kMostPower; }
};

// A piece of the integral, between two places where the curve is cut, or half of one.
struct Piece {
    double from = 0;
    double to = 0;
    End left{};   // next to `from`
    End right{};  // next to `to`
    double value = 0;
    double absolute = 0;  // the integral of |f|
    double error = kInfinity;
    int in_vain = 0;  // how often it was cut in half in a row without halving its error too
};

// A place where the curve is cut: the larger the rank, the more exactly it is known.
struct Cut {
    double x = 0;
    int rank = 0;
};
constexpr int kZero = 0;
constexpr int kTop = 1;
constexpr int kPlace = 2;  // where a part of the formula is 0 or turns around
constexpr int kJump = 3;
constexpr int kNoValueThere = 4;

class Integrator {
  public:
    Integrator(const Prepared& f, expr::AngleMode angle_mode, double a, double b,
               std::string_view variable, std::size_t most_values)
        : f_(f),
          angle_mode_(angle_mode),
          a_(a),
          b_(b),
          variable_(variable),
          most_values_(most_values) {}

    std::expected<IntegralValue, std::string> run() {
        if (!std::isfinite(b_ - a_)) return std::unexpected(kInaccurate);
        if (!look()) return std::unexpected(*problem_);
        std::vector<Cut> points{{a_, kPlace}};
        points.insert(points.end(), cuts_.begin(), cuts_.end());
        points.push_back({b_, kPlace});
        std::vector<Piece> pieces;
        double unknown = 0;
        for (std::size_t i = 0; i + 1 < points.size(); ++i) {
            Piece piece{.from = points[i].x, .to = points[i + 1].x};
            piece.left = end_at(points[i], 1, piece.to - piece.from);
            piece.right = end_at(points[i + 1], -1, piece.to - piece.from);
            if (piece.left.is_infinite() || piece.right.is_infinite()) {
                return std::unexpected(kInfinite);
            }
            unknown += piece.left.unknown + piece.right.unknown;
            pieces.push_back(piece);
        }
        for (Piece& piece : pieces) quadrature(piece);
        if (problem_) return std::unexpected(*problem_);
        const auto is_too_wrong = [&](double error) {
            double value = 0;
            for (const Piece& piece : pieces) value += piece.value;
            return !(error <= std::max(kShownDigits * std::fabs(value), noise_of(pieces)));
        };
        if (is_too_wrong(unknown)) return std::unexpected(kInaccurate);
        refine(pieces);
        if (problem_) return std::unexpected(*problem_);

        double value = 0;
        double error = unknown;
        for (const Piece& piece : pieces) {
            value += piece.value;
            error += piece.error;
        }
        if (is_too_wrong(error)) return std::unexpected(kInaccurate);
        const double noise = noise_of(pieces);
        IntegralValue result{.value = known_digits(value, noise), .area = kNoValue};
        // The area is the sum of the pieces between the zeros, if each keeps its sign: the integral
        // of |f| over it is the integral of f, or its negative.
        const bool signs_kept =
            cut_at_zeros_ && std::ranges::all_of(pieces, [](const Piece& piece) {
                return piece.absolute - std::fabs(piece.value) <= kAim * piece.absolute;
            });
        if (signs_kept) {
            result.area = 0;
            for (const Piece& piece : pieces) {
                result.area += std::fabs(piece.value);
                result.below = result.below || piece.value < -noise;
            }
        } else {
            result.below =
                std::ranges::any_of(ys_, [](double y) { return y < 0; }) ||
                std::ranges::any_of(pieces, [&](const Piece& piece) {
                    return piece.value < -noise || piece.absolute - std::fabs(piece.value) > noise;
                });
        }
        return result;
    }

  private:
    // How wrong the sum of the pieces can be because their values are rounded. These errors are
    // sometimes positive and sometimes negative, so in the sum they grow like the square root of
    // the number of pieces.
    static double noise_of(const std::vector<Piece>& pieces) {
        // Not from the sum of the squares: the square of 10^200 is infinite.
        double noise = 0;
        for (const Piece& piece : pieces) noise = std::hypot(noise, piece.absolute);
        return kNoise * noise;
    }

    // A value that can be wrong by `noise`, without the digits that are not known. That matters
    // where the positive and the negative parts are almost equal: ∫(sin(x), 0, 6.28) is
    // 0.0000050730866, the difference of two numbers next to 2. And ∫(sin(x), 0, 2pi) is 0.
    static double known_digits(double value, double noise) {
        if (std::fabs(value) <= noise) return 0;
        const double first = std::floor(std::log10(std::fabs(value)));
        const double last = std::ceil(std::log10(noise));  // the last digit that is known
        if (first - last >= 9) return value;               // the 10 digits that are shown
        if (first < last) return 0;
        return std::stod(std::format("{:.{}e}", value, static_cast<int>(first - last)));
    }

    // The value at place + distance, also where the distance is much smaller than a digit of the
    // place (near.hpp). With complex numbers, as in |x + 2i|, only as evaluate() does it.
    double near(double place, double distance, Place kind = Place::Meant) {
        ++values_;
        if (f_.complex) return evaluate(f_, angle_mode_, place + distance).value_or(kNoValue);
        return evaluate_near(f_, angle_mode_, place, distance, kind, TooSmall::Zero);
    }

    // The value at x, with all its digits also right next to an end or a place: 1 - cos(x) is not 0
    // at 10^-9.
    double at(double x) {
        const auto after = std::ranges::lower_bound(known_, x);
        const auto closest =
            after == known_.end() || (after != known_.begin() && x - after[-1] < *after - x)
                ? after - 1
                : after;
        return near(*closest, x - *closest);
    }

    // The value at x, or at the x next to it: sin(x)/x has none at 0, but next to it.
    double value_near(double x) {
        double y = at(x);
        if (std::isnan(y)) y = at(std::nextafter(x, kInfinity));
        if (std::isnan(y)) y = at(std::nextafter(x, -kInfinity));
        return y;
    }

    // There is no value from `left` to `right`, which are the last places with one.
    void no_value_between(double left, double right, double shown) {
        if (problem_) return;
        // Values too large for a double next to it, as for e^(1/x) at 0.
        if (std::fabs(at(left)) > 1e300 || std::fabs(at(right)) > 1e300) {
            problem_ = kInfinite;
            return;
        }
        problem_ =
            std::format("There is no value at {} = {}, so this integral cannot be calculated",
                        variable_, shown_number(shown));
    }

    // ---- The first look ----

    // Looks at the curve in kSamples + 1 places, and finds where to cut it. Returns false if the
    // integral cannot be calculated; then problem_ says why.
    bool look() {
        std::optional<std::vector<double>> places;
        if (f_.complex) {
            places.emplace();  // not known
        } else {
            places = special_places(f_, angle_mode_, a_, b_);
        }
        if (places) places_ = *places;
        known_ = places_;
        known_.insert(known_.end(), {a_, b_});
        if (a_ < 0 && 0 < b_) known_.push_back(0);
        std::ranges::sort(known_);

        const double step = (b_ - a_) / kSamples;
        for (int i = 0; i <= kSamples; ++i) {
            double x = i == kSamples ? b_ : a_ + step * i;
            if (std::fabs(x) < 1e-9 * step) x = 0;  // where many curves have a pole or an end
            xs_.push_back(x);
            ys_.push_back(at(x));
        }
        for (const double y : ys_) {
            if (!std::isnan(y)) scale_ = std::max(scale_, std::fabs(y));
        }
        find_places_without_value(step);
        if (!problem_) find_jumps(step);
        if (problem_) return false;
        if (!places) {
            problem_ = kInaccurate;
            return false;
        }
        for (const double x : places_) {
            cuts_.push_back({x, std::isnan(at(x)) ? kNoValueThere : kPlace});
        }
        find_tops();
        std::vector<Cut> zeros = find_zeros();
        cut_at_zeros_ = zeros.size() <= kMostZeros;
        if (cut_at_zeros_) cuts_.insert(cuts_.end(), zeros.begin(), zeros.end());

        // In order; of two cuts at almost the same place, the one known more exactly.
        std::ranges::sort(cuts_, {}, &Cut::x);
        std::vector<Cut> kept;
        for (Cut cut : cuts_) {
            if (std::fabs(cut.x) < 1e-290) cut.x = 0;
            const double close = 1e-12 * std::min(b_ - a_, 1000 * std::max(1.0, std::fabs(cut.x)));
            if (cut.x - a_ <= close || b_ - cut.x <= close) continue;
            if (!kept.empty() && cut.x - kept.back().x <= close) {
                if (cut.rank > kept.back().rank) kept.back() = cut;
                continue;
            }
            kept.push_back(cut);
        }
        cuts_ = std::move(kept);
        cut_long_pieces();
        return true;
    }

    // A large number may stand for ∞, as in ∫(e^(-x^2), -10^99, 10^99): next to the place at 0,
    // the curve is a tiny part of the piece.
    void cut_long_pieces() {
        std::vector<Cut> cuts;
        double from = a_;
        const auto cut_piece = [&](double to) {
            const double length = to - from;
            // The shape next to an end is about as large as its x, or 1.
            for (double d = length * kShrink; d > 10 * std::max(1.0, std::fabs(from));
                 d *= kShrink) {
                cuts.push_back({from + d, kPlace});
            }
            for (double d = length * kShrink; d > 10 * std::max(1.0, std::fabs(to)); d *= kShrink) {
                cuts.push_back({to - d, kPlace});
            }
        };
        for (const Cut& cut : cuts_) {
            cut_piece(cut.x);
            cuts.push_back(cut);
            from = cut.x;
        }
        cut_piece(b_);
        std::ranges::sort(cuts, {}, &Cut::x);
        cuts_ = std::move(cuts);
    }

    // Where the curve has no value: at a single x, as sin(x)/x at 0, it is cut there. Along a
    // piece, as √x for x < 0, the integral cannot be calculated.
    void find_places_without_value(double step) {
        for (std::size_t i = 0; i < ys_.size();) {
            if (!std::isnan(ys_[i])) {
                ++i;
                continue;
            }
            std::size_t end = i;
            while (end < ys_.size() && std::isnan(ys_[end])) ++end;
            const double left = i > 0 ? last_value(xs_[i - 1], xs_[i]) : a_;
            const double right = end < ys_.size() ? last_value(xs_[end], xs_[end - 1]) : b_;
            if (right - left > 1e-6 * step || end - i == ys_.size()) {
                no_value_between(left, right, xs_[i]);
                return;
            }
            cuts_.push_back({left / 2 + right / 2, kNoValueThere});
            i = end;
        }
    }

    // The last x on the way from `inside`, where the curve has a value, to `outside`, where it
    // has none.
    double last_value(double inside, double outside) {
        for (int k = 0; k < kHalvings; ++k) {
            const double middle = inside + (outside - inside) / 2;
            if (middle == inside || middle == outside) break;
            (std::isnan(at(middle)) ? outside : inside) = middle;
        }
        return inside;
    }

    // Jumps and poles where the curve changes sign, as tan(x) at π/2: where y changes much more
    // between two values than next to them.
    void find_jumps(double step) {
        const std::size_t n = ys_.size();
        const auto change = [this](std::size_t i) {  // NaN next to a place without value
            return std::fabs(ys_[i + 1] - ys_[i]);
        };
        const double least = 1e-12 * scale_;
        std::vector<std::pair<double, std::size_t>> looks;  // (change, i)
        for (std::size_t i = 0; i + 1 < n; ++i) {
            const double here = change(i);
            if (!(here > least)) continue;
            const double before = i > 0 && !std::isnan(change(i - 1)) ? change(i - 1) : 0;
            const double after = i + 2 < n && !std::isnan(change(i + 1)) ? change(i + 1) : 0;
            if (here > 4 * std::max(before, after)) looks.emplace_back(here, i);
        }
        std::ranges::sort(looks, std::greater{});
        if (looks.size() > kMostJumps) looks.resize(kMostJumps);
        for (const auto& [unused, i] : looks) {
            if (const std::optional<Cut> cut = jump_between(i, step)) cuts_.push_back(*cut);
            if (problem_) return;
        }
    }

    // Looks closer and closer at the place between values i and i + 1 where y changes most. If the
    // curve is only steep there, y changes less and less. At a jump it does not, and near a pole it
    // changes more and more.
    std::optional<Cut> jump_between(std::size_t i, double step) {
        double a = xs_[i];
        double b = xs_[i + 1];
        double ya = ys_[i];
        double yb = ys_[i + 1];
        const double enough = std::fabs(yb - ya) / 4;
        for (int k = 0; k < kHalvings; ++k) {
            const double middle = a + (b - a) / 2;
            if (middle == a || middle == b) break;
            const double y = at(middle);
            if (std::isnan(y)) {  // exactly at the pole, or a piece without value
                const double left = last_value(a, middle);
                const double right = last_value(b, middle);
                if (right - left > 1e-6 * step) {
                    no_value_between(left, right, middle);
                    return std::nullopt;
                }
                return Cut{middle, kNoValueThere};
            }
            if (std::fabs(y - ya) > std::fabs(yb - y)) {
                b = middle;
                yb = y;
            } else {
                a = middle;
                ya = y;
            }
            if (std::fabs(yb - ya) < enough) return std::nullopt;
        }
        return Cut{a / 2 + b / 2, kJump};
    }

    // Whether the curve is already cut at a jump or pole between `from` and `to`.
    bool has_jump(double from, double to) const {
        return std::ranges::any_of(cuts_, [&](const Cut& cut) {
            return cut.rank >= kJump && cut.x >= from && cut.x <= to;
        });
    }

    // The highest and lowest points. A curve such as |x - 1| has a corner there, which slows the
    // quadrature down, and 1/√|x - 1| a pole. With more than kMostTops, every second one, or
    // every third, and so on.
    void find_tops() {
        std::vector<std::pair<std::size_t, bool>> found;  // (i, highest)
        for (std::size_t i = 1; i + 1 < ys_.size(); ++i) {
            const double before = ys_[i - 1];
            const double y = ys_[i];
            const double after = ys_[i + 1];
            if (std::isnan(before) || std::isnan(y) || std::isnan(after)) continue;
            const bool highest = y >= before && y > after;
            const bool lowest = y <= before && y < after;
            if (!highest && !lowest) continue;
            if (has_jump(xs_[i - 1], xs_[i + 1])) continue;
            // The curve is cut at its places already, and these are exact.
            const auto place = std::ranges::lower_bound(places_, xs_[i - 1]);
            if (place != places_.end() && *place <= xs_[i + 1]) continue;
            found.emplace_back(i, highest);
        }
        const std::size_t every = (found.size() + kMostTops - 1) / kMostTops;
        for (std::size_t k = 0; k < found.size(); k += every) {
            cuts_.push_back(top_near(found[k].first, found[k].second));
        }
    }

    // The highest or lowest point between values i - 1 and i + 1, by golden section search; or
    // where the curve has no value, as 1/√|x - 1/3| at 1/3.
    Cut top_near(std::size_t i, bool highest) {
        constexpr double kGolden = 0.6180339887498949;
        const double sign = highest ? -1 : 1;
        const auto height = [&](double x) { return sign * at(x); };  // the top is the lowest
        double a = xs_[i - 1];
        double b = xs_[i + 1];
        double c = b - kGolden * (b - a);
        double d = a + kGolden * (b - a);
        double hc = height(c);
        double hd = height(d);
        for (int k = 0; k < 200; ++k) {
            if (std::isnan(hc)) return {c, kNoValueThere};
            if (std::isnan(hd)) return {d, kNoValueThere};
            if (hc < hd) {
                b = d;
                d = c;
                hd = hc;
                c = b - kGolden * (b - a);
                if (!(a < c && c < d)) break;
                hc = height(c);
            } else {
                a = c;
                c = d;
                hc = hd;
                d = a + kGolden * (b - a);
                if (!(c < d && d < b)) break;
                hd = height(d);
            }
        }
        // A pole exactly at an x between the last ones looked at.
        int count = 0;
        for (double x = a; x < b && count < 8; x = std::nextafter(x, b), ++count) {
            if (std::isnan(at(x))) return {x, kNoValueThere};
        }
        return {hc < hd ? c : d, kTop};
    }

    // Where the values change sign, except at a jump or pole.
    std::vector<Cut> find_zeros() {
        std::vector<Cut> zeros;
        for (std::size_t i = 0; i + 1 < ys_.size(); ++i) {
            const double y = ys_[i];
            const double next = ys_[i + 1];
            if (std::isnan(y) || std::isnan(next)) continue;
            if (y == 0) {
                if (i > 0 && !std::isnan(ys_[i - 1]) && ys_[i - 1] != 0 &&
                    (ys_[i - 1] < 0) != (next < 0) && next != 0) {
                    zeros.push_back({xs_[i], kZero});
                }
                continue;
            }
            if (next == 0 || (y < 0) == (next < 0) || has_jump(xs_[i], xs_[i + 1])) continue;
            double a = xs_[i];
            double b = xs_[i + 1];
            for (int k = 0; k < kHalvings; ++k) {
                const double middle = a + (b - a) / 2;
                if (middle == a || middle == b) break;
                const double value = at(middle);
                if (std::isnan(value)) break;
                ((value < 0) == (y < 0) ? a : b) = middle;
            }
            zeros.push_back({a / 2 + b / 2, kZero});
            if (zeros.size() > kMostZeros) break;
        }
        return zeros;
    }

    // ---- Next to the ends ----

    // How the curve behaves next to a cut, on the side of `sign`, in a piece `width` wide.
    End end_at(const Cut& cut, double sign, double width) {
        const double end = cut.x;
        End found = shape_at(end, sign, width);
        // Next to a pole at √2, it matters that √2 is meant, and not the double next to it. For
        // another curve, that would only move it by the rounding of the place.
        constexpr double kTiny = 1e-290;
        const double meant = near(end, sign * kTiny);
        const double itself = near(end, sign * kTiny, Place::Itself);
        const double size = std::max(std::fabs(meant), std::fabs(near(end, sign * width / 2)));
        found.kind = std::fabs(meant - itself) <= 1e-9 * size ? Place::Itself : Place::Meant;
        return found;
    }

    End shape_at(double end, double sign, double width) {
        constexpr double kClosest = 1e-296;
        const End close = law(end, sign, kClosest, width);
        if (close.known && !close.is_pole()) return close;
        // Next to a place where a part of the formula is 0 and turns around, as x^3 - 3x + 2 does
        // at 1, the values are only rounding. Then the curve follows another law farther away.
        const double away = 1e-12 * std::max(std::fabs(end), std::min(width, 1.0));
        End farther = law(end, sign, std::max(away, kClosest), width);
        if (farther.known && farther.drift < 1e-3 &&
            (!close.known || std::fabs(farther.power - close.power) > 0.01)) {
            farther.least = farther.distance;
            return farther;
        }
        return close;
    }

    // The law of the curve at distances of `s` or more. Next to a pole where the values overflow,
    // the distances are larger.
    End law(double end, double sign, double s, double width) {
        for (; s * 1e4 <= width / 4; s *= 1e4) {
            const double first = near(end, sign * s);
            const double second = near(end, sign * s * 1e2);
            const double third = near(end, sign * s * 1e4);
            if (std::isnan(first) || std::isnan(second) || std::isnan(third)) continue;
            End found{.value = first, .distance = s};
            if (first == 0 && second == 0 && third == 0) {
                found.unknown = zero_part(end, sign, s * 1e4, width / 4);
                return found;
            }
            if (!(second / first > 0 && third / second > 0)) return found;
            found.known = true;
            found.power = std::log(second / first) / std::log(1e2);
            const double farther_power = std::log(third / second) / std::log(1e2);
            found.drift = std::fabs(farther_power - found.power) / std::log(1e2);
            return found;
        }
        return {};
    }

    // Where the curve is 0 next to an end but not farther away, its values next to the end may
    // have lost all their digits. The integral over that part is not known: about its width times
    // the first value that is not 0. (For x^100 or e^(-1/x), that value is too small to matter.)
    double zero_part(double end, double sign, double zero, double farthest) {
        double nonzero = zero;
        double y = 0;
        while (y == 0 && nonzero < farthest) {
            nonzero = std::min(nonzero * 1e10, farthest);
            y = near(end, sign * nonzero);
            if (std::isnan(y)) return 0;
            if (y == 0) zero = nonzero;
        }
        if (y == 0) return 0;
        while (nonzero > 1.01 * zero) {
            const double middle = zero * std::sqrt(nonzero / zero);
            const double value = near(end, sign * middle);
            if (std::isnan(value)) break;
            if (value == 0) {
                zero = middle;
            } else {
                nonzero = middle;
                y = value;
            }
        }
        return nonzero * std::fabs(y);
    }

    // ---- The quadrature ----

    // The tanh-sinh quadrature of a piece: its value, and how wrong that can be.
    void quadrature(Piece& piece) {
        const double c = piece.from / 2 + piece.to / 2;
        const double d = piece.to / 2 - piece.from / 2;
        // For each end: the nodes before `limit` have values. Beyond it, x is too close to the end
        // for a double; there, or where the values have lost their digits, those next to a pole
        // come from c·s^power.
        struct Side {
            double end;
            double sign;  // the way from the end into the piece
            const End* near;
            double limit = kInfinity;
            double last = 0;  // |y| at the last node with a value
        };
        Side sides[] = {{piece.from, 1, &piece.left}, {piece.to, -1, &piece.right}};
        double sum = 0;
        double absolute = 0;
        double modeled = 0;  // the part of `absolute` from c·s^power
        const auto add = [&](double term) {
            sum += term;
            absolute += std::fabs(term);
        };
        const auto add_node = [&](double t, Side& side) {
            if (t < side.limit) {
                const double r = distance_at(t);
                const double w = weight_at(t, r);
                const double s = d * r;
                double y = kNoValue;
                if (w != 0 && s > side.near->least) {
                    y = near(side.end, side.sign * s, side.near->kind);
                }
                if (std::isnan(y) && r >= 1e-3) {  // not next to the end
                    const double x = side.end + side.sign * s;
                    y = value_near(x);
                    if (std::isnan(y)) no_value_between(x, x, x);
                }
                if (!std::isnan(y)) {
                    add(w * y);
                    side.last = std::fabs(y);
                    return;
                }
                side.limit = t;
            }
            if (side.near->is_pole()) {
                const double term = model_term(*side.near, t, d);
                add(term);
                modeled += std::fabs(term);
            }
        };
        // From the left end, as c is rounded: next to 10^9, by up to 6·10^-8.
        double middle = near(piece.from, d, piece.left.kind);
        if (std::isnan(middle)) middle = value_near(c);
        if (std::isnan(middle)) {
            no_value_between(c, c, c);
        } else {
            add(std::numbers::pi / 2 * middle);
        }
        double h = 1;
        for (double t = 1; t < kLastNode; ++t) {
            for (Side& side : sides) add_node(t, side);
        }
        std::vector<double> levels{d * h * sum};
        for (int level = 1; level <= kMostLevel; ++level) {
            h /= 2;
            for (double t = h; t < kLastNode; t += 2 * h) {
                for (Side& side : sides) add_node(t, side);
            }
            levels.push_back(d * h * sum);
            piece.value = levels.back();
            piece.absolute = d * h * absolute;
            piece.error = error_of(levels, piece.absolute);
            for (const Side& side : sides) {
                if (side.near->is_pole()) {
                    // c·s^power is right only as far as the power does not drift.
                    const double a = side.near->power + 1;
                    piece.error += d * h * modeled * std::min(1.0, 2 * side.near->drift / (a * a));
                } else if (side.limit < kInfinity) {
                    // The part next to the end that the nodes do not reach.
                    piece.error += d * distance_at(side.limit - h) * side.last;
                }
            }
            if (level >= kLeastLevel && piece.error <= kTolerance * piece.absolute) break;
            if (values_ > most_values_) break;
        }
    }

    // The term of the quadrature for t, where the curve goes like c·s^power next to the end: the
    // weight times c·(d·r)^power. With logarithms, as r is less than 10^-308 for t > 6.5.
    static double model_term(const End& end, double t, double d) {
        const double u = std::numbers::pi * std::sinh(t);
        const double log_r = std::log(2.0) - (u + std::log1p(std::exp(-u)));
        const double r = std::exp(log_r);
        const double log_term = std::log(std::numbers::pi / 2 * std::cosh(t) * (2 - r)) +
                                std::log(std::fabs(end.value)) +
                                end.power * std::log(d / end.distance) + (end.power + 1) * log_r;
        return std::copysign(std::exp(log_term), end.value);
    }

    // The error of the last of the sums at the levels so far (D. H. Bailey's estimate): each
    // level about doubles the digits that are right, once the sums have begun to settle.
    static double error_of(const std::vector<double>& levels, double absolute) {
        if (levels.size() < 3) return kInfinity;
        if (absolute == 0) return 0;
        const double last = levels.back();
        const double d1 = std::fabs(last - levels[levels.size() - 2]);
        const double d2 = std::fabs(last - levels[levels.size() - 3]);
        if (d1 == 0) return 0;
        const double e1 = std::log(d1 / absolute);
        const double e2 = std::log(std::max(d2, d1) / absolute);
        if (e1 >= 0 || e2 >= 0) return d1;
        return std::max(absolute * std::exp(std::max(e1 * e1 / e2, 2 * e1)), kLeastOfChange * d1);
    }

    // Cuts the piece with the largest error in half, again and again, until the error of the
    // whole integral is small enough, or cutting does not help.
    void refine(std::vector<Piece>& pieces) {
        while (values_ <= most_values_ && !problem_) {
            double value = 0;
            double error = 0;
            for (const Piece& piece : pieces) {
                value += piece.value;
                error += piece.error;
            }
            if (error <= std::max(kAim * std::fabs(value), noise_of(pieces))) return;
            const auto worst = std::ranges::max_element(pieces, {}, [](const Piece& piece) {
                return piece.in_vain >= kMostInVain ? -1.0 : piece.error;
            });
            if (worst->in_vain >= kMostInVain) return;
            const double middle = worst->from / 2 + worst->to / 2;
            if (!(worst->from < middle && middle < worst->to)) {
                worst->in_vain = kMostInVain;
                continue;
            }
            Piece left{.from = worst->from, .to = middle, .left = worst->left};
            Piece right{.from = middle, .to = worst->to, .right = worst->right};
            quadrature(left);
            quadrature(right);
            if (!(left.error + right.error < worst->error / 2)) {
                left.in_vain = right.in_vain = worst->in_vain + 1;
            }
            *worst = left;
            pieces.insert(worst + 1, right);
        }
    }

    const Prepared& f_;
    expr::AngleMode angle_mode_;
    double a_;
    double b_;
    std::string_view variable_;
    std::size_t most_values_;
    std::vector<double> places_;  // where something narrow can be (places.hpp)
    std::vector<double> known_;   // these, the ends and 0
    std::vector<double> xs_;
    std::vector<double> ys_;
    double scale_ = 0;  // the largest |y|
    std::vector<Cut> cuts_;
    bool cut_at_zeros_ = true;
    std::size_t values_ = 0;
    std::optional<std::string> problem_;
};

}  // namespace

std::expected<IntegralValue, std::string> integrate(const Prepared& f, expr::AngleMode angle_mode,
                                                    double from, double to,
                                                    std::string_view variable,
                                                    std::size_t most_values) {
    if (from == to) return IntegralValue{.area = 0};
    const double sign = from < to ? 1 : -1;
    auto result =
        Integrator(f, angle_mode, std::min(from, to), std::max(from, to), variable, most_values)
            .run();
    if (result && result->value != 0) result->value *= sign;
    return result;
}

}  // namespace calc::sheet
