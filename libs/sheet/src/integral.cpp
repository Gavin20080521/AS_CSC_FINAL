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

#include "calc/expr/display.hpp"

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
// The quadrature of a piece doubles its values at each level, up to 2 * 7 * 2^7 of them.
constexpr int kLeastLevel = 3;
// The nodes are for t up to this: next to a pole, as for x^-0.999 at 0, they still matter at t
// = 10.
constexpr double kLastNode = 12;
constexpr int kMostLevel = 7;
// The levels of a piece stop when its error is at most this times the integral of |f| over it.
constexpr double kTolerance = 1e-14;
// The pieces with the largest errors are cut in half until the error is at most this times the
// integral.
constexpr double kAim = 1e-12;
// The sheet shows 10 digits: the error must be smaller than this times the integral.
constexpr double kShownDigits = 1e-11;
// Each value of the curve can be wrong in its last digits, so the integral can be wrong by this
// times the integral of |f|.
constexpr double kNoise = 16 * kEpsilon;
// Where the curve goes like s^power at an end, with power at most this, it is infinite: 1/x.
constexpr double kMostPower = -1 + 1e-3;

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
    double drift = 0;  // how much the power changes, for each factor e in the distance
    bool infinite = false;
    double value = kNoValue;  // at `distance` from the end
    double distance = 0;
    double unknown = 0;  // the integral next to the end where the values have lost their digits
};

// A piece of the integral, between two places where the curve is cut, or half of one.
struct Piece {
    double from = 0;
    double to = 0;
    End left;   // next to `from`
    End right;  // next to `to`
    double value = 0;
    double absolute = 0;  // the integral of |f|
    double error = kInfinity;
    bool done = false;  // cutting it in half does not make its error smaller
};

// A place where the curve is cut: the larger the rank, the more exactly it is known.
struct Cut {
    double x = 0;
    int rank = 0;
};
constexpr int kZero = 0;
constexpr int kTop = 1;
constexpr int kJump = 2;
constexpr int kNoValueThere = 3;

class Integrator {
  public:
    Integrator(const Integrand& f, double a, double b, std::string_view variable,
               std::size_t most_values)
        : f_(f), a_(a), b_(b), variable_(variable), most_values_(most_values) {}

    std::expected<IntegralValue, std::string> run() {
        if (!std::isfinite(b_ - a_)) return std::unexpected(kInaccurate);
        if (!look()) return std::unexpected(*problem_);
        std::vector<double> points{a_};
        for (const Cut& cut : cuts_) points.push_back(cut.x);
        points.push_back(b_);
        std::vector<Piece> pieces;
        for (std::size_t i = 0; i + 1 < points.size(); ++i) {
            Piece piece{.from = points[i], .to = points[i + 1]};
            piece.left = end_at(piece.from, 1, piece.to - piece.from);
            piece.right = end_at(piece.to, -1, piece.to - piece.from);
            if (piece.left.infinite || piece.right.infinite) return std::unexpected(kInfinite);
            add_uncertainty(piece.from, piece.left);
            add_uncertainty(piece.to, piece.right);
            uncertainty_ += piece.left.unknown + piece.right.unknown;
            pieces.push_back(piece);
        }
        for (Piece& piece : pieces) quadrature(piece);
        if (problem_) return std::unexpected(*problem_);
        refine(pieces);
        if (problem_) return std::unexpected(*problem_);

        double value = 0;
        double absolute = 0;
        double error = uncertainty_;
        for (const Piece& piece : pieces) {
            value += piece.value;
            absolute += piece.absolute;
            error += piece.error;
        }
        const double noise = kNoise * absolute;
        if (!(error <= std::max(kShownDigits * std::fabs(value), noise))) {
            return std::unexpected(kInaccurate);
        }
        IntegralValue result{.value = value, .area = kNoValue};
        if (std::fabs(value) <= noise) {
            result.value = 0;  // as ∫(sin(x), 0, 2pi) is
        } else if (noise > kShownDigits * std::fabs(value)) {
            // The positive and negative parts are equal up to the last digits of the values.
            return std::unexpected(kInaccurate);
        }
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
    double at(double x) {
        ++values_;
        const double y = f_(x);
        return std::isfinite(y) ? y : kNoValue;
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
                        variable_, expr::format_for_display(shown));
    }

    // ---- The first look ----

    // Looks at the curve in kSamples + 1 places, and finds where to cut it. Returns false if the
    // integral cannot be calculated; then problem_ says why.
    bool look() {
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
        if (!problem_) find_tops();
        if (problem_) return false;
        std::vector<Cut> zeros = find_zeros();
        cut_at_zeros_ = zeros.size() <= kMostZeros;
        if (cut_at_zeros_) cuts_.insert(cuts_.end(), zeros.begin(), zeros.end());

        // In order; of two cuts at almost the same place, the one known more exactly.
        std::ranges::sort(cuts_, {}, &Cut::x);
        const double close = 1e-12 * (b_ - a_);
        std::vector<Cut> kept;
        for (Cut cut : cuts_) {
            if (std::fabs(cut.x) < 1e-290) cut.x = 0;
            if (cut.x - a_ <= close || b_ - cut.x <= close) continue;
            if (!kept.empty() && cut.x - kept.back().x <= close) {
                if (cut.rank > kept.back().rank) kept.back() = cut;
                continue;
            }
            kept.push_back(cut);
        }
        cuts_ = std::move(kept);
        return true;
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

    // How the curve behaves next to `end`, on the side of `sign`, in a piece `width` wide. The
    // smallest distance is 10^4 times the rounding of x at the end, so that it hardly matters
    // where exactly between two digits of x a pole is; at 0, x has digits enough. Near a pole
    // where the values overflow, the distances are larger.
    End end_at(double end, double sign, double width) {
        double s = std::max(std::fabs(end) * 0x1p-50 * 1e4, 1e-296);
        for (int k = 0; k < 160 && s * 1e4 <= width / 4; ++k, s *= 1e4) {
            double distances[3];
            double values[3];
            for (int i = 0; i < 3; ++i) {
                const double x = end + sign * s * (i == 0 ? 1 : i == 1 ? 1e2 : 1e4);
                distances[i] = std::fabs(x - end);  // exactly
                values[i] = at(x);
            }
            if (std::ranges::any_of(values, [](double y) { return std::isnan(y); })) continue;
            End found{.value = values[0], .distance = distances[0]};
            if (values[0] == 0 && values[1] == 0 && values[2] == 0) {
                found.unknown = zero_part(end, sign, distances[2], width / 4);
                return found;
            }
            const bool same_sign = values[0] != 0 && values[1] != 0 && values[2] != 0 &&
                                   (values[0] < 0) == (values[1] < 0) &&
                                   (values[1] < 0) == (values[2] < 0);
            if (!same_sign) return found;
            const auto power = [&](int i) {
                return std::log(values[i + 1] / values[i]) /
                       std::log(distances[i + 1] / distances[i]);
            };
            found.known = true;
            found.power = power(0);
            found.drift = std::fabs(power(0) - power(1)) / std::log(100.0);
            found.infinite = std::min(power(0), power(1)) <= kMostPower;
            return found;
        }
        return {};
    }

    // Where the curve is 0 next to an end but not farther away, its values next to the end may
    // have lost their digits: 1 - cos(x) is 0 for x < 10^-8, so (1 - cos(x))/x^2 is 0 there
    // instead of 1/2. The integral over that part is not known: about its width times the first
    // value that is not 0. (For x^100 or e^(-1/x), that value is too small to matter.)
    double zero_part(double end, double sign, double zero, double farthest) {
        double nonzero = zero;
        double y = 0;
        while (y == 0 && nonzero < farthest) {
            nonzero = std::min(nonzero * 10, farthest);
            y = at(end + sign * nonzero);
            if (std::isnan(y)) return 0;
            if (y == 0) zero = nonzero;
        }
        if (y == 0) return 0;
        for (int k = 0; k < 200 && zero < nonzero; ++k) {
            const double middle = zero + (nonzero - zero) / 2;
            if (middle == zero || middle == nonzero) break;
            const double value = at(end + sign * middle);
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

    // A pole next to an end that is not exactly there, as 1/√(sin(x)) next to x = pi, which is
    // π rounded: the integral is not known better than its part between two digits of x. (Where
    // the curve only rises a little, as at its highest points, this part is too small to matter.)
    void add_uncertainty(double end, const End& near) {
        if (!near.known || near.power > -0.1 || end == 0 || std::isnan(at(end))) return;
        // The integral of c·s^power from 0 to u is c·u^a / a, for a = power + 1.
        const double a = near.power + 1;
        const double u = std::fabs(end) * kEpsilon;
        uncertainty_ += std::fabs(near.value * near.distance * std::pow(u / near.distance, a) / a);
    }

    // ---- The quadrature ----

    // The tanh-sinh quadrature of a piece: its value, and how wrong that can be.
    void quadrature(Piece& piece) {
        const double c = piece.from / 2 + piece.to / 2;
        const double d = piece.to / 2 - piece.from / 2;
        // For each end: the nodes before `limit` are good. A node is not, where it is the end
        // itself, as x has no more digits, or where the curve goes to infinity. Beyond it, where
        // the curve goes to infinity like c·s^power, the values come from that.
        struct Side {
            double end;
            double sign;  // the way from the end into the piece
            const End* near;
            bool model;
            double limit = kInfinity;
            double last = 0;  // |y| at the last good node
        };
        const auto has_model = [](const End& end) { return end.known && end.power < 0; };
        Side sides[] = {{piece.from, 1, &piece.left, has_model(piece.left)},
                        {piece.to, -1, &piece.right, has_model(piece.right)}};
        double sum = 0;
        double absolute = 0;
        double modeled = 0;  // the part of `absolute` from c·s^power
        const auto add = [&](double w, double y) {
            sum += w * y;
            absolute += w * std::fabs(y);
        };
        const auto add_node = [&](double t, Side& side) {
            if (t < side.limit) {
                const double r = distance_at(t);
                const double w = weight_at(t, r);
                const double x = side.end + side.sign * (d * r);
                double y = kNoValue;
                if (w != 0 && x != side.end) {
                    y = at(x);
                    if (std::isnan(y) && r >= 1e-3) {  // not next to the end
                        y = value_near(x);
                        if (std::isnan(y)) no_value_between(x, x, x);
                    }
                }
                if (!std::isnan(y)) {
                    // x is rounded, which matters next to a pole that is not at 0, as for
                    // 1/√(1 - x) at 1: the value is moved to where the node should be.
                    if (side.near->known) {
                        y *= std::pow(d * r / std::fabs(x - side.end), side.near->power);
                    }
                    add(w, y);
                    side.last = std::fabs(y);
                    return;
                }
                side.limit = t;
            }
            if (side.model) {
                const double term = model_term(*side.near, t, d);
                sum += term;
                absolute += std::fabs(term);
                modeled += std::fabs(term);
            }
        };
        const double middle = value_near(c);
        if (std::isnan(middle)) {
            no_value_between(c, c, c);
        } else {
            add(std::numbers::pi / 2, middle);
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
                if (side.model) {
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
        return absolute * std::exp(std::max(e1 * e1 / e2, 2 * e1));
    }

    // Cuts the piece with the largest error in half, again and again, until the error of the
    // whole integral is small enough, or cutting does not help.
    void refine(std::vector<Piece>& pieces) {
        while (values_ <= most_values_ && !problem_) {
            double value = 0;
            double absolute = 0;
            double error = 0;
            for (const Piece& piece : pieces) {
                value += piece.value;
                absolute += piece.absolute;
                error += piece.error;
            }
            if (error <= std::max(kAim * std::fabs(value), kNoise * absolute)) return;
            const auto worst = std::ranges::max_element(
                pieces, {}, [](const Piece& piece) { return piece.done ? -1.0 : piece.error; });
            if (worst->done) return;
            const double middle = worst->from / 2 + worst->to / 2;
            if (!(worst->from < middle && middle < worst->to)) {
                worst->done = true;
                continue;
            }
            Piece left{.from = worst->from, .to = middle, .left = worst->left};
            Piece right{.from = middle, .to = worst->to, .right = worst->right};
            quadrature(left);
            quadrature(right);
            if (!(left.error + right.error < worst->error)) {
                worst->done = true;
                continue;
            }
            *worst = left;
            pieces.insert(worst + 1, right);
        }
    }

    const Integrand& f_;
    double a_;
    double b_;
    std::string_view variable_;
    std::size_t most_values_;
    std::vector<double> xs_;
    std::vector<double> ys_;
    double scale_ = 0;  // the largest |y|
    std::vector<Cut> cuts_;
    bool cut_at_zeros_ = true;
    double uncertainty_ = 0;
    std::size_t values_ = 0;
    std::optional<std::string> problem_;
};

}  // namespace

std::expected<IntegralValue, std::string> integrate(const Integrand& f, double from, double to,
                                                    std::string_view variable,
                                                    std::size_t most_values) {
    if (from == to) return IntegralValue{.area = 0};
    const double sign = from < to ? 1 : -1;
    auto result =
        Integrator(f, std::min(from, to), std::max(from, to), variable, most_values).run();
    if (result && result->value != 0) result->value *= sign;
    return result;
}

std::expected<IntegralValue, std::string> integrate(const Prepared& f, expr::AngleMode angle_mode,
                                                    double from, double to,
                                                    std::string_view variable,
                                                    std::size_t most_values) {
    return integrate(
        [&f, angle_mode](double x) { return evaluate(f, angle_mode, x).value_or(kNoValue); }, from,
        to, variable, most_values);
}

}  // namespace calc::sheet
