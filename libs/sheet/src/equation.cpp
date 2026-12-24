#include "calc/sheet/equation.hpp"

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <format>
#include <memory>
#include <numbers>
#include <numeric>
#include <utility>

#include "calc/expr/builtins.hpp"
#include "calc/expr/display.hpp"
#include "calc/expr/fraction.hpp"
#include "calc/sheet/derivative.hpp"
#include "calc/sheet/formula.hpp"
#include "calc/sheet/points.hpp"
#include "rational.hpp"

namespace calc::sheet {
namespace {

using namespace rational;
using Form = ExactNumber::Form;
using Outcome = Solutions::Outcome;

// Numbers this close, relative to their size, are the same: as for exact results (exact.hpp).
constexpr double kRelative = 1e-14;
// A polynomial of a higher degree is solved as other equations are, as x^100 = 2 is.
constexpr std::size_t kMostDegree = 30;
// With a range, the solutions of a periodic equation are listed, but not more than this.
constexpr std::size_t kMostListed = 1000;

// ---- Polynomials ----

// A number of a polynomial: exactly, if it can be (3, 1/2, 2.5), and how large the numbers were
// that made it. A coefficient that is far smaller than that is 0 but for rounding, as the x^2 of
// sin(1)^2 x^2 + cos(1)^2 x^2 - x^2 is.
struct Coefficient {
    double value = 0;
    std::optional<Rational> exact{};
    double size = 0;  // at least |value|
};

// Coefficient i belongs to x^i. Empty for 0: the last coefficient is never 0.
using Polynomial = std::vector<Coefficient>;

double value_of(const Rational& r) {
    return static_cast<double>(r.above) / static_cast<double>(r.below);
}

Coefficient constant(double value, std::optional<Rational> exact = std::nullopt) {
    if (exact) value = value_of(*exact);
    return {value, exact, std::fabs(value)};
}

const Coefficient kZero = constant(0, Rational{0, 1, false});
const Coefficient kOne = constant(1, Rational{1, 1, false});

// A number that the sheet calculated, exactly if it is a fraction, as >Frac finds them.
std::optional<Rational> rational_of(double value) {
    const std::optional<expr::Fraction> fraction = expr::find_fraction(value);
    if (!fraction) return std::nullopt;
    return Rational{fraction->numerator, fraction->denominator, false};
}

bool is_zero(const Coefficient& c) {
    if (c.exact) return c.exact->above == 0;
    return std::fabs(c.value) <= kRelative * c.size;
}

Coefficient sum(const Coefficient& a, const Coefficient& b) {
    std::optional<Rational> exact;
    if (a.exact && b.exact) exact = plus(*a.exact, *b.exact);
    Coefficient result{a.value + b.value, exact, a.size + b.size};
    if (exact) result.value = value_of(*exact);
    return result;
}

Coefficient product(const Coefficient& a, const Coefficient& b) {
    std::optional<Rational> exact;
    if (a.exact && b.exact) exact = rational::product(*a.exact, *b.exact);
    Coefficient result{a.value * b.value, exact, a.size * b.size};
    if (exact) result.value = value_of(*exact);
    return result;
}

Coefficient negative(Coefficient a) {
    a.value = -a.value;
    if (a.exact) a.exact = negated(*a.exact);
    return a;
}

Polynomial trimmed(Polynomial p) {
    while (!p.empty() && is_zero(p.back())) p.pop_back();
    return p;
}

Polynomial sum(const Polynomial& a, const Polynomial& b) {
    Polynomial result(std::max(a.size(), b.size()), kZero);
    for (std::size_t i = 0; i < result.size(); ++i) {
        result[i] = sum(i < a.size() ? a[i] : kZero, i < b.size() ? b[i] : kZero);
    }
    return trimmed(std::move(result));
}

std::optional<Polynomial> product(const Polynomial& a, const Polynomial& b) {
    if (a.empty() || b.empty()) return Polynomial{};
    if (a.size() + b.size() - 2 > kMostDegree) return std::nullopt;
    Polynomial result(a.size() + b.size() - 1, kZero);
    for (std::size_t i = 0; i < a.size(); ++i) {
        for (std::size_t j = 0; j < b.size(); ++j) {
            result[i + j] = sum(result[i + j], product(a[i], b[j]));
        }
    }
    return trimmed(std::move(result));
}

// Why an expression is no polynomial in the unknown. Usually it only is not one, as sin(x) and
// 2^x are; but a part without the unknown can also have no value, as sqrt(-1) has.
struct NotPolynomial {
    std::string error{};  // the error of that part, or empty
};
using Expansion = std::expected<Polynomial, NotPolynomial>;

std::unexpected<NotPolynomial> not_polynomial() { return std::unexpected(NotPolynomial{}); }

// While the expression of a function is looked at, what its parameter stands for: the argument of
// the call, which is part of the expression around the call. Without one, the parameter is the
// unknown itself.
struct Binding {
    const ExpressionPtr* argument = nullptr;
    const Binding* outer = nullptr;
    mutable std::optional<Expansion> expanded{};  // the argument as a polynomial, once it is known
    mutable bool walked = false;                  // see PeriodFinder
};

// Whether the expression has the parameter of the function that it belongs to. A call in it has
// its own; only its argument counts.
bool has_parameter(const Expression& e) {
    if (e.kind == Kind::Parameter) return true;
    if (e.kind == Kind::Call) return has_parameter(*e.parts[0]);
    if (e.kind == Kind::Integral) return has_parameter(*e.parts[1]) || has_parameter(*e.parts[2]);
    return std::ranges::any_of(e.parts,
                               [](const ExpressionPtr& part) { return has_parameter(*part); });
}

// Writes an expression as a polynomial in the unknown, if it is one, such as (x + 1)^2 - x.
class Expander {
  public:
    explicit Expander(expr::AngleMode angle_mode) : angle_mode_(angle_mode) {}

    Expansion expand(const ExpressionPtr& pointer, const Binding* binding) {
        const Expression& e = *pointer;
        switch (e.kind) {
            case Kind::Number: {
                std::optional<Rational> exact = exact_number(e.name, e.value);
                if (!exact) exact = rational_of(e.value);
                return trimmed({constant(e.value, exact)});
            }
            case Kind::Constant:  // π and e
                return trimmed({constant(e.value)});
            case Kind::Ans:
            case Kind::Variable:
                return trimmed({constant(e.value, rational_of(e.value))});
            case Kind::Parameter:
                if (binding == nullptr) return Polynomial{kZero, kOne};  // the unknown
                return argument_of(*binding);
            case Kind::Negate: {
                Expansion inner = expand(e.parts[0], binding);
                if (inner) {
                    for (Coefficient& c : *inner) c = negative(c);
                }
                return inner;
            }
            case Kind::Add:
            case Kind::Subtract: {
                const Expansion a = expand(e.parts[0], binding);
                if (!a) return a;
                Expansion b = expand(e.parts[1], binding);
                if (!b) return b;
                if (e.kind == Kind::Subtract) {
                    for (Coefficient& c : *b) c = negative(c);
                }
                return sum(*a, *b);
            }
            case Kind::Multiply: {
                const Expansion a = expand(e.parts[0], binding);
                if (!a) return a;
                const Expansion b = expand(e.parts[1], binding);
                if (!b) return b;
                std::optional<Polynomial> result = product(*a, *b);
                if (!result) return not_polynomial();
                return *result;
            }
            case Kind::Divide:
                return quotient(pointer, binding);
            case Kind::Power:
                return power(pointer, binding);
            case Kind::Builtin:
                return evaluated(pointer, binding);
            case Kind::Call: {
                const Binding inner{.argument = &e.parts[0], .outer = binding};
                return expand(e.parts[1], &inner);
            }
            case Kind::Integral:  // the sheet puts its value in its place first
                return not_polynomial();
        }
        return not_polynomial();  // not reached
    }

    // What a parameter stands for, as a polynomial.
    Expansion argument_of(const Binding& binding) {
        if (!binding.expanded) binding.expanded = expand(*binding.argument, binding.outer);
        return *binding.expanded;
    }

  private:
    Expansion quotient(const ExpressionPtr& pointer, const Binding* binding) {
        Expansion above = expand(pointer->parts[0], binding);
        if (!above) return above;
        const Expansion below = expand(pointer->parts[1], binding);
        if (!below) return below;
        if (below->size() > 1) return not_polynomial();          // 1/x
        if (below->empty()) return evaluated(pointer, binding);  // the evaluator says why not
        const Coefficient& d = below->front();
        for (Coefficient& c : *above) {
            std::optional<Rational> exact;
            if (c.exact && d.exact) exact = rational::quotient(*c.exact, *d.exact);
            c = {c.value / d.value, exact, c.size / std::fabs(d.value)};
            if (exact) c.value = value_of(*exact);
        }
        return trimmed(std::move(*above));
    }

    Expansion power(const ExpressionPtr& pointer, const Binding* binding) {
        const Expansion exponent = expand(pointer->parts[1], binding);
        if (!exponent) return exponent;
        if (exponent->size() > 1) return not_polynomial();  // 2^x
        const Expansion base = expand(pointer->parts[0], binding);
        if (!base) return base;
        const Coefficient k = exponent->empty() ? kZero : exponent->front();
        const bool whole = k.exact ? k.exact->below == 1 : std::trunc(k.value) == k.value;
        if (whole && base->size() <= 1 && std::fabs(k.value) <= 1000) {
            // A number to a whole power, exactly if it can be: 2^10, 3^-2.
            const Coefficient b = base->empty() ? kZero : base->front();
            if (b.exact && (k.value >= 0 || b.exact->above != 0)) {
                if (const auto exact =
                        rational::power(*b.exact, static_cast<std::int64_t>(k.value))) {
                    return trimmed({constant(0, *exact)});
                }
            }
            return evaluated(pointer, binding);
        }
        if (base->size() <= 1) return evaluated(pointer, binding);  // a number: (-8)^(1/3), 2^0.5
        if (!whole || k.value < 0) return not_polynomial();         // x^0.5, x^-1
        if (k.value * static_cast<double>(base->size() - 1) > static_cast<double>(kMostDegree)) {
            return not_polynomial();
        }
        Polynomial result{kOne};
        for (int i = 0; i < static_cast<int>(k.value); ++i) result = *product(result, *base);
        return result;
    }

    // A part that is a number, such as sqrt(2), calculated as the evaluator does.
    Expansion evaluated(const ExpressionPtr& pointer, const Binding* binding) {
        double parameter = 0;
        if (has_parameter(*pointer)) {
            if (binding == nullptr) return not_polynomial();  // the unknown inside sin, sqrt …
            const Expansion argument = argument_of(*binding);
            if (!argument) return argument;
            if (argument->size() > 1) return not_polynomial();
            parameter = argument->empty() ? 0 : argument->front().value;
        }
        const auto value = evaluate(Prepared{.expression = pointer}, angle_mode_, parameter);
        if (!value) return std::unexpected(NotPolynomial{value.error()});
        return trimmed({constant(*value, rational_of(*value))});
    }

    expr::AngleMode angle_mode_;
};

std::vector<double> values_of(const Polynomial& p) {
    std::vector<double> values;
    for (const Coefficient& c : p) values.push_back(c.value);
    return values;
}

double at(const std::vector<double>& c, double x) {
    double y = 0;
    for (std::size_t i = c.size(); i-- > 0;) y = y * x + c[i];
    return y;
}

// The real roots of a x^2 + b x + c, sorted, for coefficients that are decimals: a discriminant
// that is 0 but for rounding is 0. The formula is the one that does not lose digits when b^2 is
// much larger than 4ac.
std::vector<double> quadratic_roots(double a, double b, double c) {
    const double discriminant = b * b - 4 * a * c;
    if (std::fabs(discriminant) <= kRelative * (b * b + std::fabs(4 * a * c))) {
        return {-b / (2 * a)};
    }
    if (discriminant < 0) return {};
    const double q = -(b + std::copysign(std::sqrt(discriminant), b)) / 2;
    std::vector<double> roots{q / a, c / q};
    std::ranges::sort(roots);
    return roots;
}

// Where the polynomial changes sign between a and b, which have values of opposite signs.
double halve(const std::vector<double>& c, double a, double b) {
    double ya = at(c, a);
    for (int i = 0; i < 2000; ++i) {
        const double middle = a + (b - a) / 2;
        if (middle <= a || middle >= b) break;
        const double y = at(c, middle);
        if (y == 0) return middle;
        if ((y < 0) == (ya < 0)) {
            a = middle;
            ya = y;
        } else {
            b = middle;
        }
    }
    return std::fabs(at(c, a)) <= std::fabs(at(c, b)) ? a : b;
}

// The real roots of a polynomial of degree 1 or more, sorted, each once. Between two neighboring
// roots of the derivative the polynomial only goes up or only down, so it has at most one root
// there. If it is `square_free` (it has no root twice), a root is always a change of sign;
// otherwise a root of the derivative where it is 0 but for rounding is a root too, as for
// x^4 - 4x^2 + 4 = (x^2 - 2)^2.
std::vector<double> real_roots(const std::vector<double>& c, bool square_free) {
    const std::size_t n = c.size() - 1;
    if (n == 1) return {-c[0] / c[1]};
    if (n == 2) return quadratic_roots(c[2], c[1], c[0]);
    std::vector<double> slope(n);
    for (std::size_t i = 1; i <= n; ++i) slope[i - 1] = static_cast<double>(i) * c[i];
    const std::vector<double> turns = real_roots(slope, false);
    double bound = 1;  // all roots are between -bound and bound (Cauchy)
    for (std::size_t i = 0; i < n; ++i) bound = std::max(bound, 1 + std::fabs(c[i] / c[n]));
    std::vector<double> ends{-bound};
    for (const double turn : turns) {
        if (-bound < turn && turn < bound) ends.push_back(turn);
    }
    ends.push_back(bound);
    std::vector<double> roots;
    for (std::size_t i = 0; i + 1 < ends.size(); ++i) {
        const double ya = at(c, ends[i]);
        const double yb = at(c, ends[i + 1]);
        if (ya == 0) {
            roots.push_back(ends[i]);
        } else if (yb != 0 && (ya < 0) != (yb < 0)) {
            roots.push_back(halve(c, ends[i], ends[i + 1]));
        }
    }
    if (!square_free) {
        for (const double turn : turns) {
            double size = 0;
            for (std::size_t i = c.size(); i-- > 0;) {
                size = size * std::fabs(turn) + std::fabs(c[i]);
            }
            if (std::fabs(at(c, turn)) <= 1e-12 * size) roots.push_back(turn);
        }
    }
    std::ranges::sort(roots);
    std::vector<double> kept;
    for (const double root : roots) {
        if (kept.empty() || root - kept.back() > 1e-12 * std::max(1.0, std::fabs(root))) {
            kept.push_back(root);
        }
    }
    return kept;
}

// ---- Exact polynomials ----

using Exact = std::vector<Rational>;  // coefficient i belongs to x^i

std::optional<Exact> exact_of(const Polynomial& p) {
    Exact exact;
    for (const Coefficient& c : p) {
        if (!c.exact) return std::nullopt;
        exact.push_back(*c.exact);
    }
    return exact;
}

// The remainder of a divided by b, whose last coefficient is not 0. Nothing if a number gets too
// large for Rational.
std::optional<Exact> remainder(Exact a, const Exact& b) {
    while (a.size() >= b.size() && !a.empty()) {
        const auto factor = rational::quotient(a.back(), b.back());
        if (!factor) return std::nullopt;
        const std::size_t shift = a.size() - b.size();
        for (std::size_t i = 0; i < b.size(); ++i) {
            const auto part = rational::product(*factor, b[i]);
            if (!part) return std::nullopt;
            const auto difference = plus(a[shift + i], negated(*part));
            if (!difference) return std::nullopt;
            a[shift + i] = *difference;
        }
        a.pop_back();  // 0 now
        while (!a.empty() && a.back().above == 0) a.pop_back();
    }
    return a;
}

// a divided by b, if b divides it.
std::optional<Exact> divided(Exact a, const Exact& b) {
    Exact result(a.size() - b.size() + 1, Rational{0, 1, false});
    while (a.size() >= b.size()) {
        const auto factor = rational::quotient(a.back(), b.back());
        if (!factor) return std::nullopt;
        const std::size_t shift = a.size() - b.size();
        result[shift] = *factor;
        for (std::size_t i = 0; i < b.size(); ++i) {
            const auto part = rational::product(*factor, b[i]);
            if (!part) return std::nullopt;
            const auto difference = plus(a[shift + i], negated(*part));
            if (!difference) return std::nullopt;
            a[shift + i] = *difference;
        }
        a.pop_back();
    }
    if (std::ranges::any_of(a, [](const Rational& r) { return r.above != 0; })) return std::nullopt;
    return result;
}

// The polynomial with each of its roots once: p divided by the greatest common divisor of p and
// its derivative. Nothing if the numbers get too large.
std::optional<Exact> square_free(const Exact& p) {
    Exact slope;
    for (std::size_t i = 1; i < p.size(); ++i) {
        const auto term = rational::product(p[i], Rational{static_cast<std::int64_t>(i), 1, false});
        if (!term) return std::nullopt;
        slope.push_back(*term);
    }
    Exact a = p;
    Exact b = slope;
    while (!b.empty()) {
        std::optional<Exact> rest = remainder(a, b);
        if (!rest) return std::nullopt;
        a = std::move(b);
        b = std::move(*rest);
    }
    if (a.size() <= 1) return p;  // no root twice
    return divided(p, a);
}

std::optional<Rational> exact_at(const Exact& p, const Rational& x) {
    Rational y{0, 1, false};
    for (std::size_t i = p.size(); i-- > 0;) {
        const auto times_x = rational::product(y, x);
        if (!times_x) return std::nullopt;
        const auto next = plus(*times_x, p[i]);
        if (!next) return std::nullopt;
        y = *next;
    }
    return y;
}

ExactNumber exact_fraction(const Rational& r) {
    return {.form = Form::Fraction, .whole = r.above, .below = r.below};
}

// m = outside^2 · inside, where inside has no square factor. Trial division up to the cube root
// of m leaves at most two prime factors, which are a square only if they are the same.
std::pair<std::int64_t, std::int64_t> split_square(std::int64_t m) {
    std::int64_t outside = 1;
    std::int64_t inside = 1;
    for (std::int64_t d = 2; d * d * d <= m; ++d) {
        while (m % (d * d) == 0) {
            m /= d * d;
            outside *= d;
        }
        if (m % d == 0) {
            m /= d;
            inside *= d;
        }
    }
    const auto root = static_cast<std::int64_t>(std::llround(std::sqrt(static_cast<double>(m))));
    if (root > 1 && root * root == m) return {outside * root, inside};
    return {outside, inside * m};
}

// The real roots of q = c + b x + a x^2 exactly, sorted: (−b ± √D)/2a, with D = b^2 − 4ac.
// Nothing if a number gets too large.
std::optional<std::vector<Solution>> exact_quadratic(const Exact& q) {
    const Rational& a = q[2];
    const Rational& b = q[1];
    const Rational& c = q[0];
    const auto b2 = rational::product(b, b);
    const auto ac = rational::product(a, c);
    const auto four_ac = ac ? rational::product(*ac, Rational{4, 1, false}) : std::nullopt;
    if (!b2 || !four_ac) return std::nullopt;
    const auto d = plus(*b2, negated(*four_ac));
    const auto two_a = rational::product(a, Rational{2, 1, false});
    if (!d || !two_a) return std::nullopt;
    if (d->above < 0) return std::vector<Solution>{};
    if (d->above == 0) {
        const auto root = rational::quotient(negated(b), *two_a);
        if (!root) return std::nullopt;
        return std::vector<Solution>{{value_of(*root), exact_fraction(*root)}};
    }
    // √(p/q) = (s_p / (s_q r_q)) √(r_p r_q), where p = s_p² r_p and q = s_q² r_q.
    const auto [sp, rp] = split_square(d->above);
    const auto [sq, rq] = split_square(d->below);
    const auto r = times(rp, rq);
    const auto t = times(sq, rq);  // √D = (sp / t) √r
    if (!r || !t) return std::nullopt;
    // x = (−b ± (sp/t)√r) / 2a: over the common denominator l of b and sp/t, then divided by 2a.
    const std::int64_t l = std::lcm(b.below, *t);
    const auto whole = times(-b.above, l / b.below);
    const auto with_root = times(sp, l / *t);
    const auto w = whole ? times(*whole, two_a->below) : std::nullopt;
    const auto s = with_root ? times(*with_root, two_a->below) : std::nullopt;
    const auto below = times(l, two_a->above);
    if (!w || !s || !below) return std::nullopt;
    const std::int64_t sign = *below < 0 ? -1 : 1;  // so that the number below is positive
    const std::int64_t whole_part = sign * *w;
    const std::int64_t root_part = std::llabs(*s);
    const std::int64_t q_part = sign * *below;
    std::vector<Solution> roots;
    if (*r == 1) {
        for (const std::int64_t plus_minus : {-1, 1}) {
            const auto root = fraction(whole_part + plus_minus * root_part, q_part, false);
            if (!root) return std::nullopt;
            roots.push_back({value_of(*root), exact_fraction(*root)});
        }
        return roots;
    }
    // The value of the root without a difference of two large numbers, which would lose digits:
    // the other root is (c/a) divided by it.
    const double root_value = static_cast<double>(root_part) * std::sqrt(static_cast<double>(*r));
    const double far =
        (static_cast<double>(whole_part) + (whole_part < 0 ? -root_value : root_value)) /
        static_cast<double>(q_part);
    const double near = value_of(c) / value_of(a) / far;
    for (const std::int64_t plus_minus : {-1, 1}) {
        const std::int64_t times_root = plus_minus * root_part;
        const std::int64_t divisor = std::gcd(std::gcd(whole_part, times_root), q_part);
        const bool is_far = (whole_part < 0) == (plus_minus < 0);
        const double value = whole_part == 0 ? static_cast<double>(plus_minus) * root_value /
                                                   static_cast<double>(q_part)
                             : is_far ? far
                                      : near;
        if (whole_part == 0) {
            roots.push_back({value, ExactNumber{.form = Form::Root,
                                                .whole = times_root / divisor,
                                                .below = q_part / divisor,
                                                .root = *r}});
        } else {
            roots.push_back({value, ExactNumber{.form = Form::RootSum,
                                                .whole = whole_part / divisor,
                                                .below = q_part / divisor,
                                                .root = *r,
                                                .times = times_root / divisor}});
        }
    }
    return roots;  // − before +, so sorted
}

// The root of q = c + b x exactly.
std::optional<std::vector<Solution>> exact_linear(const Exact& q) {
    const auto root = rational::quotient(negated(q[0]), q[1]);
    if (!root) return std::nullopt;
    return std::vector<Solution>{{value_of(*root), exact_fraction(*root)}};
}

// The real roots of p, found as decimals. If its numbers are fractions, `distinct` is p with each
// root once: a root that is a fraction is then checked exactly, as 1/2 for 2x^3 - x^2 = 0; if what
// is left after them is a parabola, its roots are made exact too, as √2 for x^3 = 2x.
std::vector<Solution> numeric_roots(const Polynomial& p, const std::optional<Exact>& distinct) {
    std::vector<double> c;
    if (distinct) {
        for (const Rational& r : *distinct) c.push_back(value_of(r));
    } else {
        c = values_of(p);
    }
    std::vector<Solution> roots;
    for (const double root : real_roots(c, distinct.has_value())) roots.push_back({root});
    if (!distinct) return roots;
    std::optional<Exact> rest = *distinct;
    for (Solution& root : roots) {
        const std::optional<Rational> r = rational_of(root.value);
        if (!r) continue;
        const auto y = exact_at(*distinct, *r);
        if (!y || y->above != 0) continue;
        root = {value_of(*r), exact_fraction(*r)};
        if (rest) rest = divided(*rest, Exact{negated(*r), Rational{1, 1, false}});
    }
    if (rest && rest->size() == 3) {
        std::vector<Solution*> others;
        for (Solution& root : roots) {
            if (!root.exact) others.push_back(&root);
        }
        const auto exact = exact_quadratic(*rest);
        if (exact && exact->size() == others.size()) {
            for (std::size_t i = 0; i < others.size(); ++i) *others[i] = (*exact)[i];
        }
    }
    return roots;
}

// The solutions of p = 0, where p is a polynomial: exactly where they can be.
Solutions solve_polynomial(const Polynomial& p, const Interval& range) {
    if (p.empty()) return {.outcome = Outcome::Every};
    if (p.size() == 1) return {.outcome = Outcome::None};
    const std::optional<Exact> exact = exact_of(p);
    std::optional<Exact> distinct = exact ? square_free(*exact) : std::nullopt;
    if (exact && !distinct && exact->size() <= 3) distinct = exact;  // its numbers grew too large
    std::optional<std::vector<Solution>> found;
    if (distinct && distinct->size() == 2) found = exact_linear(*distinct);
    if (distinct && distinct->size() == 3) found = exact_quadratic(*distinct);
    if (!found) found = numeric_roots(p, distinct);
    if (found->empty()) return {.outcome = Outcome::NoReal};
    std::erase_if(*found, [&range](const Solution& s) { return !range.contains(s.value); });
    if (found->empty()) return {.outcome = Outcome::None};
    return {.outcome = Outcome::Found, .list = std::move(*found)};
}

// ---- Other equations ----

Prepared difference_of(const Prepared& left, const Prepared& right) {
    return {.expression = std::make_shared<const Expression>(
                Expression{.kind = Kind::Subtract, .parts = {left.expression, right.expression}}),
            .steps = left.steps + right.steps + 1,
            .depth = std::max(left.depth, right.depth) + 1};
}

// The derivative of the difference of the sides: with it, where they only touch is found to the
// last digit.
std::optional<Prepared> slope_of(const Prepared& difference, expr::AngleMode angle_mode) {
    const std::optional<ExpressionPtr> found = derivative(difference.expression, angle_mode);
    if (!found) return std::nullopt;
    Prepared slope = measure(*found);
    if (slope.steps > kMaxSteps || slope.depth > kMaxDepth) return std::nullopt;
    return slope;
}

// How large the two sides are from `from` to `to`: the middle one of |left| + |right| at 101
// values. Where their difference is 10^-9 times as large, it is 0 but for rounding.
double size_of(const Prepared& left, const Prepared& right, expr::AngleMode angle_mode, double from,
               double to) {
    std::vector<double> sizes;
    for (int i = 0; i <= 100; ++i) {
        const double x = from + (to - from) * i / 100;
        const auto a = evaluate(left, angle_mode, x);
        const auto b = evaluate(right, angle_mode, x);
        if (a && b) sizes.push_back(std::fabs(*a) + std::fabs(*b));
    }
    if (sizes.empty()) return 1;
    const auto middle = sizes.begin() + static_cast<std::ptrdiff_t>(sizes.size() / 2);
    std::ranges::nth_element(sizes, middle);
    return *middle > 0 ? *middle : 1;
}

// Sorted, and each once: two that are the same but for rounding are one.
std::vector<double> distinct(std::vector<double> xs) {
    std::ranges::sort(xs);
    std::vector<double> kept;
    for (const double x : xs) {
        if (kept.empty() || x - kept.back() > 1e-9 * std::max(1.0, std::fabs(x))) {
            kept.push_back(x);
        }
    }
    return kept;
}

// Where the difference of the sides changes sign beyond ±1000, as ln(x) - 20 does at 4.85·10^8: it
// is looked at at 10^3, 10^3.05, … 10^300, on the sides that the range leaves open. A value of
// exactly 0 counts only alone: many of them one after the other are numbers too small for a
// double, as e^(-x) gives beyond 745. Nothing found counts on a side where the difference goes up
// and down: there it has more zeros between the values looked at, and `too_many` is set.
std::vector<double> far_zeros(const Prepared& difference, const Prepared* slope,
                              expr::AngleMode angle_mode, const Interval& range, bool& too_many) {
    constexpr double kNoValue = std::numeric_limits<double>::quiet_NaN();
    const auto value = [&](const Prepared& f, double x) {
        const auto y = evaluate(f, angle_mode, x);
        return y ? *y : kNoValue;
    };
    std::vector<double> found;
    for (const double side : {-1.0, 1.0}) {
        if (std::isfinite(side < 0 ? range.from : range.to)) continue;
        std::vector<double> xs;
        std::vector<double> ys;
        int turns = 0;  // how often the slope changes its sign
        double last_slope = kNoValue;
        for (int step = 0; step <= 5940; ++step) {
            const double x = side * std::pow(10.0, 3 + step * 0.05);
            xs.push_back(x);
            ys.push_back(range.contains(x) ? value(difference, x) : kNoValue);
            if (slope != nullptr && !std::isnan(ys.back())) {
                const double s = value(*slope, x);
                if (s != 0 && !std::isnan(s)) {
                    if (!std::isnan(last_slope) && (s < 0) != (last_slope < 0)) ++turns;
                    last_slope = s;
                }
            }
        }
        std::vector<double> here;
        for (std::size_t k = 0; k < xs.size(); ++k) {
            const double y = ys[k];
            if (y == 0 && (k == 0 || ys[k - 1] != 0) && (k + 1 == ys.size() || ys[k + 1] != 0)) {
                here.push_back(xs[k]);
            }
            if (k + 1 == xs.size() || std::isnan(y) || std::isnan(ys[k + 1]) || y == 0 ||
                ys[k + 1] == 0 || (y < 0) == (ys[k + 1] < 0)) {
                continue;
            }
            double a = std::min(xs[k], xs[k + 1]);
            double b = std::max(xs[k], xs[k + 1]);
            double ya = value(difference, a);
            for (int i = 0; i < 2000; ++i) {
                const double middle = a + (b - a) / 2;
                if (middle <= a || middle >= b) break;
                const double ym = value(difference, middle);
                if (std::isnan(ym)) break;
                if ((ym < 0) == (ya < 0)) {
                    a = middle;
                    ya = ym;
                } else {
                    b = middle;
                }
            }
            // Not a pole, where the difference stays large.
            if (std::fabs(ya) <= 1e-6 * std::max(std::fabs(y), std::fabs(ys[k + 1]))) {
                here.push_back(a);
            }
        }
        if (here.empty()) continue;
        if (turns > 2) {
            too_many = true;
            return {};
        }
        found.insert(found.end(), here.begin(), here.end());
    }
    return found;
}

// An equation that is neither a polynomial nor periodic: its solutions are searched for from -10
// to 10, -100 to 100 and -1000 to 1000, or within the range; and farther if there are none.
Solutions solve_numerically(const Prepared& left, const Prepared& right, const Prepared& difference,
                            expr::AngleMode angle_mode, const Interval& range) {
    const std::optional<Prepared> slope = slope_of(difference, angle_mode);
    std::vector<std::pair<double, double>> parts;
    if (range.bounded()) {
        parts.emplace_back(range.from, range.to);
    } else {
        for (const double width : {10.0, 100.0, 1000.0}) {
            const double from = std::max(-width, range.from);
            const double to = std::min(width, range.to);
            if (from < to) parts.emplace_back(from, to);
        }
    }
    std::vector<double> xs;
    for (std::size_t i = 0; i < parts.size(); ++i) {
        const auto [from, to] = parts[i];
        const Search search{.from = from, .to = to, .count = range.bounded() ? 4001u : 2001u};
        const Zeros zeros = zeros_of(left, right, slope ? &*slope : nullptr, angle_mode, search);
        if (zeros.too_many) return {.outcome = Outcome::TooMany};
        if (zeros.everywhere && i == 0) return {.outcome = Outcome::Every};
        if (zeros.along) return {.outcome = Outcome::Along};
        xs.insert(xs.end(), zeros.xs.begin(), zeros.xs.end());
    }
    if (xs.empty() && !range.bounded()) {
        bool too_many = false;
        xs = far_zeros(difference, slope ? &*slope : nullptr, angle_mode, range, too_many);
        if (too_many) return {.outcome = Outcome::TooMany};
    }
    xs = distinct(std::move(xs));
    std::erase_if(xs, [&range](double x) { return !range.contains(x); });
    if (xs.size() > kMostSolutions) return {.outcome = Outcome::TooMany};
    if (xs.empty()) return {.outcome = Outcome::None};
    Solutions solutions{.outcome = Outcome::Found};
    for (const double x : xs) solutions.list.push_back({x});
    return solutions;
}

// ---- Periodic equations ----

bool is_periodic(expr::Builtin id) {
    return id == expr::Builtin::Sin || id == expr::Builtin::Cos || id == expr::Builtin::Tan;
}

// The period of an expression whose unknown is only inside sin, cos and tan of a x + b: the least
// common multiple of their periods, 2π/|a| (π/|a| for tan), or 360/|a| (180/|a|) in degrees.
class PeriodFinder {
  public:
    PeriodFinder(Expander& expander, expr::AngleMode angle_mode)
        : expander_(expander), angle_mode_(angle_mode) {}

    std::optional<double> period_of(const ExpressionPtr& e) {
        walk(e, nullptr);
        if (!periodic_ || periods_.empty()) return std::nullopt;
        double period = periods_.front();
        for (const double other : periods_) {
            // period = n/m · other in lowest terms: m · period = n · other is a multiple of both.
            const std::optional<expr::Fraction> ratio = expr::find_fraction(period / other);
            if (!ratio || ratio->denominator > 1000) return std::nullopt;
            period *= static_cast<double>(ratio->denominator);
        }
        return period;
    }

    // The shortest period of a sin, cos or tan: the search must look closer than that.
    double shortest() const { return std::ranges::min(periods_); }

  private:
    void walk(const ExpressionPtr& pointer, const Binding* binding) {
        if (!periodic_) return;
        const Expression& e = *pointer;
        if (e.kind == Kind::Parameter) {
            if (binding == nullptr) {
                periodic_ = false;  // the unknown outside sin, cos and tan
            } else if (!binding->walked) {
                binding->walked = true;
                walk(*binding->argument, binding->outer);
            }
            return;
        }
        if (e.kind == Kind::Builtin && is_periodic(e.builtin->id)) {
            const Expansion argument = expander_.expand(e.parts[0], binding);
            if (!argument || argument->size() > 2) {
                periodic_ = false;
            } else if (argument->size() == 2) {
                const double turn =
                    angle_mode_ == expr::AngleMode::Degrees ? 360 : 2 * std::numbers::pi;
                const double frequency = std::fabs(argument->back().value);
                periods_.push_back((e.builtin->id == expr::Builtin::Tan ? turn / 2 : turn) /
                                   frequency);
            }
            return;
        }
        if (e.kind == Kind::Call) {
            const Binding inner{.argument = &e.parts[0], .outer = binding};
            walk(e.parts[1], &inner);
            return;
        }
        for (const ExpressionPtr& part : e.parts) walk(part, binding);
    }

    Expander& expander_;
    expr::AngleMode angle_mode_;
    std::vector<double> periods_;
    bool periodic_ = true;
};

// The solutions within one period, with the period after which each comes again. Solutions at
// equal distances are one with a shorter period: sin(x) = 0 has 0 and π, which are x = kπ; of the
// solutions 0, π/3, π and 5π/3 of sin(2x) = sin(x), 0 and π are x = kπ. `xs` is sorted, from 0 to
// less than the period. The distances must be equal to the last digits that the solutions have:
// sin(x) = 10^-12 has 10^-12 and π - 10^-12, which are not x = 10^-12 + kπ.
std::vector<Solution> grouped(const std::vector<double>& xs, double period) {
    const double close = 1e-14 * period;
    std::vector<bool> used(xs.size(), false);
    const auto find = [&](double x) {
        for (std::size_t b = 0; b < xs.size(); ++b) {
            const double gap = std::fabs(xs[b] - x);
            if (!used[b] && (gap <= close || period - gap <= close)) return b;
        }
        return xs.size();
    };
    std::vector<Solution> groups;
    for (std::size_t a = 0; a < xs.size(); ++a) {
        if (used[a]) continue;
        std::vector<std::size_t> members{a};
        for (std::size_t j = xs.size(); j >= 2; --j) {
            std::vector<std::size_t> found{a};
            for (std::size_t m = 1; m < j; ++m) {
                const std::size_t b =
                    find(xs[a] + period * static_cast<double>(m) / static_cast<double>(j));
                if (b == xs.size()) break;
                found.push_back(b);
            }
            if (found.size() == j) {
                members = std::move(found);
                break;
            }
        }
        for (const std::size_t b : members) used[b] = true;
        groups.push_back({.value = xs[a], .period = period / static_cast<double>(members.size())});
    }
    return groups;
}

// The solutions of a periodic equation: those within one period, each with "+ k·period", where
// solutions at equal distances are one, as sin(x) = 0 is x = kπ; with a range, each solution in it.
// Nothing if the equation is not periodic after all.
std::optional<Solutions> solve_periodic(const Prepared& left, const Prepared& right,
                                        const Prepared& difference, double period, double shortest,
                                        expr::AngleMode angle_mode, const Interval& range) {
    const double y_scale = size_of(left, right, angle_mode, 0, period);
    for (const double x : {0.1234, 1.2345, -2.3456}) {
        const auto a = evaluate(difference, angle_mode, x);
        const auto b = evaluate(difference, angle_mode, x + period);
        if (a.has_value() != b.has_value()) return std::nullopt;
        if (a && std::fabs(*a - *b) > 1e-9 * y_scale) return std::nullopt;
    }
    // A little more than one period, so that a solution at its ends, as x = 0 for cos(x) = 1, is
    // found as one inside it.
    const double margin = period / 10;
    const double count = std::clamp(480 * period / shortest, 2001.0, 100001.0);
    const std::optional<Prepared> slope = slope_of(difference, angle_mode);
    const Zeros zeros = zeros_of(
        left, right, slope ? &*slope : nullptr, angle_mode,
        {.from = -margin, .to = period + margin, .count = static_cast<std::size_t>(count)});
    if (zeros.everywhere) return Solutions{.outcome = Outcome::Every};
    if (zeros.too_many) return Solutions{.outcome = Outcome::TooMany};
    if (zeros.along) return Solutions{.outcome = Outcome::Along};
    // A solution at a multiple of the period but for rounding, as for sin(1000x) = 0, is at 0 if
    // the sides are equal there.
    const auto at_0 = [&](expr::AngleMode mode) {
        const auto a = evaluate(left, mode, 0);
        const auto b = evaluate(right, mode, 0);
        return a && b && std::fabs(*a - *b) <= kRelative * std::max(std::fabs(*a), std::fabs(*b));
    };
    const bool zero_at_0 = at_0(angle_mode);
    std::vector<double> xs;
    for (double x : zeros.xs) {
        x = std::fmod(x, period);
        if (x < 0) x += period;
        if (x >= period) x -= period;
        if (zero_at_0 && (x <= period * 1e-9 || x >= period * (1 - 1e-9))) x = 0;
        xs.push_back(x);
    }
    xs = distinct(std::move(xs));
    if (xs.empty()) return Solutions{.outcome = Outcome::None};

    std::vector<Solution> groups = grouped(xs, period);
    if (!std::isfinite(range.from) && !std::isfinite(range.to)) {
        return Solutions{.outcome = Outcome::Found, .list = std::move(groups)};
    }
    // A range with one end, as x ≥ 0, has infinitely many; one too long has too many to list.
    double shortest_step = period;
    for (const Solution& group : groups) shortest_step = std::min(shortest_step, group.period);
    if (!range.bounded() ||
        (range.to - range.from) / shortest_step > static_cast<double>(kMostListed)) {
        return Solutions{.outcome = Outcome::TooMany};
    }
    std::vector<double> listed;
    for (const Solution& group : groups) {
        const double step = group.period;
        const double k_from = std::floor((range.from - group.value) / step);
        const auto steps = static_cast<int>(std::ceil((range.to - range.from) / step)) + 2;
        for (int i = 0; i <= steps; ++i) {
            double value = group.value + (k_from + i) * step;
            // An end of the range that is a solution but for rounding, as 2π for sin(x) = 0.
            for (const double end : {range.from, range.to}) {
                if (std::fabs(value - end) <= 1e-12 * std::max(1.0, std::fabs(end))) value = end;
            }
            if (range.contains(value)) listed.push_back(value);
        }
    }
    listed = distinct(std::move(listed));
    if (listed.size() > kMostListed) return Solutions{.outcome = Outcome::TooMany};
    if (listed.empty()) return Solutions{.outcome = Outcome::None};
    Solutions solutions{.outcome = Outcome::Found};
    for (const double x : listed) solutions.list.push_back({x});
    return solutions;
}

// Why the difference of the sides has no value from -1000 to 1000, if it has none there, as for
// sin(x) + sqrt(-1) = 0.
std::optional<std::string> no_value(const Prepared& difference, expr::AngleMode angle_mode) {
    std::string error;
    for (int i = 0; i <= 2000; ++i) {
        const auto y = evaluate(difference, angle_mode, -1000 + i);
        if (y) return std::nullopt;
        if (error.empty()) error = y.error();
    }
    return error;
}

// ---- Rows ----

ShownValue text_row(const std::string& text) {
    return {.formula = {.kind = FormulaKind::Text, .text = text}, .text = text, .copies = {}};
}

Formula number_text(std::string text) {
    return {.kind = FormulaKind::Number, .text = std::move(text)};
}

// k times the period, as a textbook writes it: "2kπ", "kπ/2", "360k"; "6.283185307k" with
// `decimal`.
ShownValue times_k(double period, bool decimal) {
    const Formula k = name_formula("k");
    const std::optional<expr::Fraction> turns =
        decimal ? std::nullopt : expr::find_fraction(period / std::numbers::pi);
    const std::optional<expr::Fraction> plain =
        decimal || turns ? std::nullopt : expr::find_fraction(period);
    if (!turns && !plain) {
        return {.formula = row({number_formula(period), k}),
                .text = expr::format_for_display(period) + "k",
                .copies = {}};
    }
    const expr::Fraction f = turns ? *turns : *plain;
    std::vector<Formula> above;
    std::string text;
    if (f.numerator != 1) {
        above.push_back(number_text(std::to_string(f.numerator)));
        text = std::to_string(f.numerator);
    }
    above.push_back(k);
    text += "k";
    if (turns) {
        above.push_back(number_text("π"));
        text += "π";
    }
    Formula formula = row(std::move(above));
    if (f.denominator != 1) {
        formula = {.kind = FormulaKind::Fraction,
                   .parts = {std::move(formula), number_text(std::to_string(f.denominator))}};
        text += "/" + std::to_string(f.denominator);
    }
    return {.formula = std::move(formula), .text = text, .copies = {}};
}

// A solution and its period: "π/6 + 2kπ", "30 + 360k"; only "kπ" for 0.
ShownValue periodic_value(const Solution& solution, bool decimal) {
    ShownValue k_part = times_k(solution.period, decimal);
    if (solution.value == 0) return k_part;
    const std::optional<ExactNumber> exact = decimal ? std::nullopt : find_exact(solution.value);
    Formula base = exact ? exact_formula(*exact) : number_formula(solution.value);
    const std::string base_text =
        exact ? exact_text(*exact) : expr::format_for_display(solution.value);
    return {.formula = row({std::move(base), sign("+"), std::move(k_part.formula)}),
            .text = base_text + " + " + k_part.text,
            .copies = {}};
}

}  // namespace

std::expected<Solutions, std::string> solve(const Prepared& left, const Prepared& right,
                                            expr::AngleMode angle_mode, const Interval& range) {
    Expander expander(angle_mode);
    const Prepared difference = difference_of(left, right);
    const Expansion polynomial = expander.expand(difference.expression, nullptr);
    if (polynomial) return solve_polynomial(*polynomial, range);
    if (!polynomial.error().error.empty()) return std::unexpected(polynomial.error().error);

    PeriodFinder finder(expander, angle_mode);
    std::optional<Solutions> solutions;
    if (const std::optional<double> period = finder.period_of(difference.expression)) {
        solutions =
            solve_periodic(left, right, difference, *period, finder.shortest(), angle_mode, range);
        // Too many in one period, as for sin(x) + sin(100x) = 0.5: within a range, they are
        // searched for as for other equations.
        if (solutions && solutions->outcome == Outcome::TooMany && range.bounded()) {
            solutions.reset();
        }
    }
    if (!solutions) solutions = solve_numerically(left, right, difference, angle_mode, range);
    if (solutions->outcome == Outcome::None) {
        if (std::optional<std::string> error = no_value(difference, angle_mode)) {
            return std::unexpected(std::move(*error));
        }
    }
    return *solutions;
}

std::expected<ShownValue, std::string> check(const Prepared& left, const Prepared& right,
                                             expr::AngleMode angle_mode) {
    const auto a = evaluate(left, angle_mode);
    if (!a) return std::unexpected(a.error());
    const auto b = evaluate(right, angle_mode);
    if (!b) return std::unexpected(b.error());
    Expander expander(angle_mode);
    const Expansion difference = expander.expand(difference_of(left, right).expression, nullptr);
    const bool equal = difference
                           ? difference->empty()  // 0 but for rounding
                           : std::fabs(*a - *b) <= kRelative * (std::fabs(*a) + std::fabs(*b));
    if (equal) return text_row("true");
    const std::string a_text = expr::format_for_display(*a);
    const std::string b_text = expr::format_for_display(*b);
    return ShownValue{.formula = row({{.kind = FormulaKind::Text, .text = "false: "},
                                      number_formula(*a),
                                      sign("≠"),
                                      number_formula(*b)}),
                      .text = "false: " + a_text + " ≠ " + b_text,
                      .copies = {}};
}

std::vector<ShownValue> solution_rows(const Solutions& solutions, std::string_view unknown,
                                      bool decimal) {
    switch (solutions.outcome) {
        case Outcome::None:
            return {text_row("No solution")};
        case Outcome::NoReal:
            return {text_row("No real solution")};
        case Outcome::Every:
            return {text_row(std::format("Every {} is a solution", unknown))};
        case Outcome::TooMany:
        case Outcome::Along:
            return {};
        case Outcome::Found:
            break;
    }
    std::vector<ShownValue> rows;
    bool periodic = false;
    const std::size_t shown = std::min(solutions.list.size(), kShownSolutions);
    for (std::size_t i = 0; i < shown; ++i) {
        const Solution& solution = solutions.list[i];
        periodic = periodic || solution.period != 0;
        ShownValue value = solution.period == 0
                               ? shown_value(solution.value, decimal, nullptr,
                                             decimal ? std::nullopt : solution.exact)
                               : periodic_value(solution, decimal);
        const std::string start = std::string(unknown) + " = ";
        if (value.copies.empty()) value.copies = {start + value.text};
        rows.push_back(
            {.formula = row({name_formula(unknown), sign("="), std::move(value.formula)}),
             .text = start + value.text,
             .copies = std::move(value.copies)});
    }
    if (solutions.list.size() > shown) {
        rows.push_back(text_row(std::format("and {} more", solutions.list.size() - shown)));
    }
    if (periodic) {
        rows.push_back({.formula = row({name_formula("k"), sign("∈"), number_text("ℤ")}),
                        .text = "k ∈ ℤ",
                        .copies = {}});
    }
    return rows;
}

}  // namespace calc::sheet
