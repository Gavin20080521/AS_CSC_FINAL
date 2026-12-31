#include "calc/sheet/places.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <memory>
#include <numbers>
#include <optional>
#include <utility>
#include <vector>

#include "calc/expr/builtins.hpp"
#include "calc/sheet/near.hpp"
#include "calc/sheet/special.hpp"

namespace calc::sheet {
namespace {

constexpr double kNoValue = std::numeric_limits<double>::quiet_NaN();
constexpr double kEpsilon = std::numeric_limits<double>::epsilon();

// A part is looked at in kSamples + 1 places at equal distances. Around the ends, 0 and the first
// places that are known already, it is looked at closer and closer: each distance is the one before
// times kCloser, down to kClosest times the x there.
constexpr int kSamples = 200;
constexpr double kCloser = 0.31622776601683794;  // 1/√10
constexpr double kClosest = 1e-10;
constexpr std::size_t kMostClose = 30;
constexpr std::size_t kMostPlaces = 1000;
// A wave is sin(x) going up or down once, from one turning point to the next. With fewer looks at
// each of them, it could be the same at all the places, and seem to be constant.
constexpr double kLooksForEachWave = 10;
constexpr double kMostWaves = 10000;
// The search gives up after about this many steps (Prepared::steps).
constexpr std::size_t kMostSteps = 10'000'000;
// The exponent of e^g can change by this from one of the kSamples places to the next: then e^g is
// smooth enough to be seen well at the places of an integral, which are five times closer.
constexpr double kMostChange = 2;
// g^n is smooth if n is a whole number up to this.
constexpr double kMostSmoothPower = 20;

// A distance from a place that is much smaller than any digit of it: whether the value rises or
// falls over it says which way the curve goes there.
constexpr double kTiny = 1e-150;
// The largest double is 1.8·10^308.
constexpr double kAlmostTooLarge = 1e300;

// A part of the expression that changes with x.
struct Part {
    Prepared expression;
    bool wanted = false;              // something narrow can be at its places
    std::optional<Prepared> angle{};  // for a sine, cosine or tangent, that of what
};

// The expression `e` as one of x, if its own x is `argument`: nullptr, or 2x - 1 inside f in
// f(2x - 1).
ExpressionPtr in_x(const ExpressionPtr& e, const ExpressionPtr& argument) {
    if (!argument) return e;
    return std::make_shared<const Expression>(
        Expression{.kind = Kind::Call, .parts = {argument, e}});
}

struct Point {
    double x = 0;
    double y = 0;
};

class Search {
  public:
    Search(expr::AngleMode angle_mode, double from, double to)
        : angle_mode_(angle_mode), from_(from), to_(to) {}

    std::optional<std::vector<double>> run(const ExpressionPtr& expression) {
        collect(expression, nullptr, 0);
        std::erase_if(parts_, [](const Part& part) { return !part.wanted; });
        // The smaller parts first: their places show where to look closely at the larger ones.
        std::ranges::stable_sort(parts_, {},
                                 [](const Part& part) { return part.expression.steps; });
        for (const Part& part : parts_) {
            if (part.angle && !look_at_each_wave(*part.angle)) return std::nullopt;
            const std::vector<double> found = places_of(part);
            for (const double x : found) add(x);
            if (std::max(found.size(), places_.size()) > kMostPlaces || steps_ > kMostSteps) {
                return std::nullopt;
            }
        }
        std::ranges::sort(places_);
        return std::move(places_);
    }

  private:
    // What is known about a part of the expression while the parts are collected.
    struct Size {
        std::size_t steps = 1;
        bool changes = false;  // with x
        bool narrow = false;   // something narrow can be in its curve
        double waves = 0;      // the most that a sine, cosine or tangent in it has
    };

    struct Operand {
        Prepared expression;
        Size size;
        std::size_t first;  // its parts are those in parts_ from here to the next operand
    };

    // Adds the parts of `e` that can have places of their own. Its x is `argument`, which takes
    // `before` steps.
    Size collect(const ExpressionPtr& e, const ExpressionPtr& argument, std::size_t before) {
        if (e->kind == Kind::Parameter) {
            if (!argument) parts_.push_back({{.expression = e, .steps = 1}});
            return {.changes = true};
        }
        if (e->kind == Kind::Special && is_min_or_max(*e)) {  // it has the corners of |u - v|
            return collect(with_absolute_value(*e), argument, before);
        }
        Size size;
        const auto include = [&size](const Size& inner) {
            size.steps += inner.steps;
            size.changes = size.changes || inner.changes;
            size.narrow = size.narrow || inner.narrow;
            size.waves = std::max(size.waves, inner.waves);
        };
        const std::size_t first = parts_.size();
        if (e->kind == Kind::Call) {
            const Size inner = collect(e->parts[0], argument, before);
            include(inner);
            if (!inner.changes) {
                size.steps += measure(e->parts[1]).steps;
                return size;
            }
            const std::size_t last = parts_.size();
            const Size body =
                collect(e->parts[1], in_x(e->parts[0], argument), before + inner.steps);
            include(body);
            size.changes = body.changes;
            if (body.narrow) want(first, last);  // for f(t) = e^(-t^2), it is where t is 0
            return size;
        }
        std::vector<Operand> operands;
        for (const ExpressionPtr& part : e->parts) {
            const std::size_t start = parts_.size();
            const Size inner = collect(part, argument, before);
            include(inner);
            operands.push_back({{.expression = in_x(part, argument), .steps = before + inner.steps},
                                inner,
                                start});
        }
        if (!size.changes) return size;
        if (e->kind == Kind::Special) collect_centers(*e, operands, argument, before);
        const bool is_wave = e->kind == Kind::Builtin && (e->builtin->id == expr::Builtin::Sin ||
                                                          e->builtin->id == expr::Builtin::Cos ||
                                                          e->builtin->id == expr::Builtin::Tan);
        if (is_wave) size.waves = std::max(size.waves, waves_of(operands[0]));
        if (makes_narrow(*e, operands)) {
            // g/h is large where h is almost 0, whatever g does.
            want(e->kind == Kind::Divide ? operands[1].first : first, parts_.size());
            // Many waves are not narrow: each is as wide as the others.
            if (!is_wave) size.narrow = true;
        }
        if (!follows_its_part(*e, operands)) {
            parts_.push_back({{.expression = in_x(e, argument), .steps = before + size.steps}});
            if (is_wave) parts_.back().angle = operands[0].expression;
            if (e->kind == Kind::Builtin && e->builtin->id == expr::Builtin::Tan &&
                passes_a_pole(operands[0])) {
                parts_.back().wanted = size.narrow = true;
            }
            // Where asin(g) begins to have a value, and where it turns around: a corner if g is
            // sin(x).
            if (e->kind == Kind::Builtin &&
                (e->builtin->id == expr::Builtin::Asin || e->builtin->id == expr::Builtin::Acos)) {
                parts_.back().wanted = true;
            }
        }
        return size;
    }

    // The curve of a distribution can be a narrow hill, and has its own beginning or edges: there
    // what is compared with X is as large as the mean, or as the smallest or largest X.
    void collect_centers(const Expression& e, const std::vector<Operand>& operands,
                         const ExpressionPtr& argument, std::size_t before) {
        const auto kind = distribution_kind(e);
        if (!kind) return;
        const NumberParts numbers = number_parts(e);
        double values[2] = {0, 1};
        for (std::size_t i = 0; i < numbers.count; ++i) {
            const Operand& number = operands[numbers.first + i];
            if (number.size.changes) return;
            values[i] = value(number.expression, 0);
        }
        const auto distribution = stats::make_distribution(*kind, values[0], values[1]);
        if (!distribution) return;
        std::vector<double> centers{stats::mean(*distribution).value_or(0)};
        if (*kind == stats::DistributionKind::Uniform) {
            centers = {values[0], values[1]};
        } else if (*kind != stats::DistributionKind::Normal &&
                   *kind != stats::DistributionKind::Student) {
            centers.push_back(0);
        }
        for (std::size_t i = 0; i < operands.size(); ++i) {
            const bool is_number = i >= numbers.first && i < numbers.first + numbers.count;
            if (is_number || !operands[i].size.changes) continue;
            for (const double center : centers) {
                const auto number =
                    std::make_shared<const Expression>(Expression{.value = center, .name = ""});
                const auto distance = std::make_shared<const Expression>(
                    Expression{.kind = Kind::Subtract, .parts = {e.parts[i], number}});
                parts_.push_back({{.expression = in_x(distance, argument),
                                   .steps = before + operands[i].size.steps + 2},
                                  true});
            }
        }
    }

    void want(std::size_t from, std::size_t to) {
        for (std::size_t i = from; i < to; ++i) parts_[i].wanted = true;
    }

    // Whether the curve of `e` can have something narrow because of what `e` does with its
    // operands: they are smooth, or something narrow is in one of them.
    bool makes_narrow(const Expression& e, const std::vector<Operand>& operands) {
        const auto narrow = [&](std::size_t i) { return operands[i].size.narrow; };
        switch (e.kind) {
            case Kind::Divide:
                return operands[1].size.changes && (narrow(1) || comes_near_zero(operands[1], 1));
            case Kind::Power: {
                const Operand& base = operands[0];
                const Operand& exponent = operands[1];
                if (exponent.size.changes) {
                    return narrow(0) || narrow(1) || base.size.changes ||
                           changes_fast(exponent, std::log(std::fabs(value(base.expression, 0))));
                }
                const double n = value(exponent.expression, 0);
                if (n >= 0 && n <= kMostSmoothPower && std::trunc(n) == n) return false;
                return narrow(0) || comes_near_zero(base, std::max(1.0, std::fabs(n) / 4));
            }
            case Kind::Builtin:
                switch (e.builtin->id) {
                    case expr::Builtin::Exp:
                    case expr::Builtin::Sin:
                    case expr::Builtin::Cos:
                    case expr::Builtin::Tan:
                    case expr::Builtin::Atan:
                        return narrow(0) || changes_fast(operands[0], 1);
                    case expr::Builtin::Asin:
                    case expr::Builtin::Acos:
                        return true;
                    default:  // √g, |g|, ln(g)
                        return narrow(0) || comes_near_zero(operands[0], 1);
                }
            case Kind::Special:
                return true;
            default:
                return false;
        }
    }

    double half_turn() const {
        return angle_mode_ == expr::AngleMode::Degrees ? 180 : std::numbers::pi;
    }

    // How many samples show each wave, if all are equally long.
    static int samples_for(double waves) {
        const double looks = kLooksForEachWave * std::min(waves, kMostWaves);
        return std::max(kSamples, static_cast<int>(looks));
    }

    // How many waves the sine of an angle has between the ends. If the angle itself has too many to
    // look at each, about as many.
    double waves_of(const Operand& angle) {
        if (angle.size.waves > kMostWaves) return angle.size.waves;
        double sum = 0;
        double before = kNoValue;
        for (const double x : grid(samples_for(angle.size.waves))) {
            const double y = value(angle.expression, x);
            if (std::isnan(y)) continue;
            if (!std::isnan(before)) sum += std::fabs(y - before);
            before = y;
        }
        return sum / half_turn();
    }

    // Whether the tangent of an angle has a pole between the ends: where the angle passes 90°. It
    // can, between two samples, if something narrow is in the angle, as in 1/(x - 2).
    bool passes_a_pole(const Operand& angle) {
        if (angle.size.narrow) return true;
        const auto turns = [&](double y) { return std::floor(y / half_turn() + 0.5); };
        return ever(angle, [&](double before, double y) { return turns(before) != turns(y); });
    }

    // Has the later parts looked at often enough to show each wave of the sine of this angle, also
    // where they become shorter, as in sin(x^9). Returns false if there are too many: each wave has
    // two places, a zero and a turning point.
    bool look_at_each_wave(const Prepared& angle) {
        double sum = 0;
        double x_before = 0;
        double before = kNoValue;
        for (const double x : grid(kSamples)) {
            const double y = value(angle, x);
            if (std::isnan(y)) continue;
            if (!std::isnan(before)) {
                const double waves = std::fabs(y - before) / half_turn();
                sum += waves;
                if (!(sum <= kMostPlaces / 2.0)) return false;
                const int looks = static_cast<int>(kLooksForEachWave * waves);
                for (int i = 1; i <= looks; ++i) {
                    closer_.push_back(x_before + (x - x_before) / (looks + 1) * i);
                }
            }
            x_before = x;
            before = y;
        }
        return true;
    }

    // Whether two values of an operand that are next to each other are ever `too_far` apart. Also
    // if it does not have a value everywhere, or too many waves to tell.
    template <typename TooFar>
    bool ever(const Operand& operand, const TooFar& too_far) {
        if (operand.size.waves > kMostWaves) return true;
        const int samples = samples_for(operand.size.waves);
        double before = value(operand.expression, from_);
        for (int i = 1; i <= samples; ++i) {
            const double y = value(operand.expression, sample(i, samples));
            if (std::isnan(before) || std::isnan(y) || too_far(before, y)) return true;
            before = y;
        }
        return false;
    }

    // Whether the values of an operand, times `scale`, change much from one place to the next.
    bool changes_fast(const Operand& operand, double scale) {
        return ever(operand, [scale](double before, double y) {
            return !(std::fabs((y - before) * scale) <= kMostChange);
        });
    }

    // Whether an operand comes nearer to 0 than about `factor` times what its value changes from
    // one place to the next.
    bool comes_near_zero(const Operand& operand, double factor) {
        return ever(operand, [factor](double before, double y) {
            const double least = std::min(std::fabs(before), std::fabs(y));
            return !(least > factor * std::fabs(y - before));
        });
    }

    // Whether `e` has no places besides those of its only part that changes, as -g, 3g, 3/g, g^2
    // and 2^g have none besides those of g.
    static bool follows_its_part(const Expression& e, const std::vector<Operand>& operands) {
        switch (e.kind) {
            case Kind::Negate:
                return true;
            case Kind::Multiply:
            case Kind::Divide:
            case Kind::Power:
                return std::ranges::count_if(operands, [](const Operand& operand) {
                           return operand.size.changes;
                       }) == 1;
            default:
                return false;
        }
    }

    // NaN if there is no value at x.
    double value(const Prepared& expression, double x) {
        steps_ += expression.steps;
        return evaluate(expression, angle_mode_, x).value_or(kNoValue);
    }

    // The same with all its digits, also next to the ends, 0 and the first known places: 1 - cos(x)
    // is not 0 at 10^-9.
    double exact_value(const Part& part, double x) {
        double closest = std::fabs(x - from_) < std::fabs(x - to_) ? from_ : to_;
        const auto compare = [&](double place) {
            if (std::fabs(x - place) < std::fabs(x - closest)) closest = place;
        };
        if (from_ < 0 && 0 < to_) compare(0);
        for (std::size_t i = 0; i < std::min(places_.size(), kMostClose); ++i) compare(places_[i]);
        steps_ += 3 * part.expression.steps;
        return evaluate_near(part.expression, angle_mode_, closest, x - closest);
    }

    // How the value changes over `distance` from x, which is tiny.
    double change(const Part& part, double x, double distance) {
        steps_ += 3 * part.expression.steps;
        return change_near(part.expression, angle_mode_, x, distance);
    }

    // The places at equal distances, from 0 to `samples`.
    double sample(int i, int samples = kSamples) const {
        return i == samples ? to_ : from_ + (to_ - from_) / samples * i;
    }

    // Where to look at a part.
    std::vector<double> grid(int samples) const {
        const double width = to_ - from_;
        std::vector<double> xs = closer_;
        for (int i = 0; i <= samples; ++i) xs.push_back(sample(i, samples));
        const auto around = [&](double place) {
            xs.push_back(place);
            const double closest = kClosest * std::max(std::fabs(place), std::min(1.0, width));
            for (double d = width; d > closest; d *= kCloser) {
                if (place - d > from_) xs.push_back(place - d);
                if (place + d < to_) xs.push_back(place + d);
            }
        };
        around(from_);
        around(to_);
        if (from_ < 0 && 0 < to_) around(0);
        for (std::size_t i = 0; i < std::min(places_.size(), kMostClose); ++i) around(places_[i]);
        std::ranges::sort(xs);
        const auto repeated = std::ranges::unique(xs);
        xs.erase(repeated.begin(), repeated.end());
        return xs;
    }

    // The places of a part, up to a few more than kMostPlaces.
    std::vector<double> places_of(const Part& part) {
        std::vector<Point> points;
        for (const double x : grid(kSamples)) points.push_back({x, exact_value(part, x)});
        std::vector<double> found = turning_points(part, points);
        // With the turning points, x^2 - 6x + 8 changes its sign twice, however large the distances
        // between the other points are.
        const std::size_t tops = found.size();
        for (std::size_t i = 0; i < tops; ++i) {
            points.push_back({found[i], exact_value(part, found[i])});
        }
        std::ranges::sort(points, {}, &Point::x);
        const Point* before = nullptr;  // the last one with a value other than 0
        const Point* zero = nullptr;    // the first one after it whose value is 0
        for (const Point& point : points) {
            if (found.size() > kMostPlaces) break;
            if (point.y == 0) {
                if (zero == nullptr) zero = &point;
                continue;
            }
            if (before != nullptr) {
                if (std::isnan(before->y) != std::isnan(point.y)) {
                    const double inside = std::isnan(point.y) ? before->x : point.x;
                    const double outside = std::isnan(point.y) ? point.x : before->x;
                    const double x = edge(part, inside, outside);
                    (is_overflow(part, x, outside) ? overflows_ : found).push_back(x);
                } else if ((before->y < 0) != (point.y < 0)) {
                    found.push_back(zero != nullptr ? zero->x : sign_change(part, *before, point));
                }
            }
            before = &point;
            zero = nullptr;
        }
        return found;
    }

    // The highest and lowest points between the others.
    std::vector<double> turning_points(const Part& part, const std::vector<Point>& points) {
        std::vector<double> tops;
        for (std::size_t i = 1; i + 1 < points.size() && tops.size() <= kMostPlaces; ++i) {
            const double before = points[i - 1].y;
            const double y = points[i].y;
            const double after = points[i + 1].y;
            const bool highest = y >= before && y > after;  // false if one is NaN
            const bool lowest = y <= before && y < after;
            if (!highest && !lowest) continue;
            const double a = points[i - 1].x;
            const double b = points[i + 1].x;
            if (turns_around_at(part, points[i].x)) {  // exactly there: 0 for x^2 and |x|
                tops.push_back(points[i].x);
                continue;
            }
            const bool rises = change(part, a, kTiny) > 0;
            // Not where values only differ in their last digit, as those of 1 + x^2 next to 0.
            if (rises == (change(part, b, kTiny) > 0)) continue;
            tops.push_back(turning_point(part, a, b, rises));
        }
        return tops;
    }

    // Whether the part rises or falls on both sides of x.
    bool turns_around_at(const Part& part, double x) {
        const double left = change(part, x, -kTiny);
        const double right = change(part, x, kTiny);
        return left != 0 && right != 0 && (left < 0) == (right < 0);
    }

    // Where the part stops rising between a and b, or falling.
    double turning_point(const Part& part, double a, double b, bool rises) {
        for (;;) {
            const double x = a + (b - a) / 2;
            if (x == a || x == b) break;
            const double slope = change(part, x, kTiny);
            if (std::isnan(slope) || slope == 0) return x;
            ((slope > 0) == rises ? a : b) = x;
        }
        // x^2 - 2x and |x - 1| turn around exactly at 1.
        return turns_around_at(part, b) ? b : a;
    }

    // Where the part changes its sign between a and b: at a zero, or at a pole such as that of
    // tan(x) at π/2.
    double sign_change(const Part& part, Point a, Point b) {
        for (;;) {
            const double x = a.x + (b.x - a.x) / 2;
            if (x == a.x || x == b.x) return std::fabs(a.y) < std::fabs(b.y) ? a.x : b.x;
            const double y = exact_value(part, x);
            if (std::isnan(y) || y == 0) return x;
            ((y < 0) == (a.y < 0) ? a : b) = {x, y};
        }
    }

    // The last x with a value on the way from `inside`, which has one, to `outside`.
    double edge(const Part& part, double inside, double outside) {
        for (;;) {
            const double x = inside + (outside - inside) / 2;
            if (x == inside || x == outside) return inside;
            (std::isnan(exact_value(part, x)) ? outside : inside) = x;
        }
    }

    // Whether an edge is only where a number becomes too large for a double.
    bool is_overflow(const Part& part, double edge, double outside) {
        steps_ += part.expression.steps;
        return std::fabs(exact_value(part, edge)) > kAlmostTooLarge ||
               is_too_large(part.expression, angle_mode_, std::nextafter(edge, outside));
    }

    void add(double x) {
        if (std::fabs(x) < 1e-290) x = 0;  // where √x begins: the search ends next to it
        if (!(from_ < x && x < to_)) return;
        const auto is_known = [x](double place) {
            return std::fabs(place - x) <= 8 * kEpsilon * std::fabs(x);
        };
        if (std::ranges::none_of(places_, is_known) && std::ranges::none_of(overflows_, is_known)) {
            places_.push_back(x);
        }
    }

    expr::AngleMode angle_mode_;
    double from_;
    double to_;
    std::vector<Part> parts_;
    std::vector<double> places_;
    // Where a part, or one inside it, becomes too large for a double, as 1/x^2 is next to 0.
    // Nothing is special there.
    std::vector<double> overflows_;
    std::vector<double> closer_;  // where to look besides the samples, for the waves
    std::size_t steps_ = 0;
};

}  // namespace

std::optional<std::vector<double>> special_places(const Prepared& f, expr::AngleMode angle_mode,
                                                  double from, double to) {
    if (!(from < to) || !std::isfinite(to - from)) return std::vector<double>{};
    if (f.complex) return std::nullopt;
    return Search(angle_mode, from, to).run(f.expression);
}

}  // namespace calc::sheet
