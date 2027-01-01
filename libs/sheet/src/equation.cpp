#include "calc/sheet/equation.hpp"

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <format>
#include <limits>
#include <memory>
#include <numbers>
#include <numeric>
#include <utility>

#include "calc/expr/builtins.hpp"
#include "calc/expr/display.hpp"
#include "calc/expr/fraction.hpp"
#include "calc/expr/wide.hpp"
#include "calc/sheet/derivative.hpp"
#include "calc/sheet/formula.hpp"
#include "calc/sheet/points.hpp"
#include "complex_evaluator.hpp"
#include "complex_roots.hpp"
#include "identity.hpp"
#include "rational.hpp"
#include "zeros_beside.hpp"

namespace calc::sheet {
namespace {

using namespace rational;
using expr::Wide;
using Form = ExactNumber::Form;
using Outcome = Solutions::Outcome;

// Numbers this close, relative to their size, are the same: as for exact results (exact.hpp).
constexpr double kRelative = 1e-14;
// A polynomial of a higher degree is solved as other equations are, as x^100 = 2 is.
constexpr std::size_t kMostDegree = 30;
// With a range, the solutions of a periodic equation are listed, but not more than this.
constexpr std::size_t kMostListed = 1000;

// ---- Polynomials ----

// A number of a polynomial: exactly, if it can be (3, 1/2, 2.5), and with 30 digits. (x + 7)^11 = 1
// needs them: at its solution -6, the terms are as large as 10^11 and cancel.
struct Coefficient {
    Wide value;
    std::optional<Rational> exact{};
    // How far the value can be from the exact one, because of rounding: 0 but for that is 0, as the
    // x^2 of sin(1)^2 x^2 + cos(1)^2 x^2 - x^2 is.
    double error = 0;
};

// Coefficient i belongs to x^i. Empty for 0: the last coefficient is never 0.
using Polynomial = std::vector<Coefficient>;

// Calculating with Wide numbers changes their last digits by this times their size, or less.
constexpr double kLastDigits = 0x1p-98;

double value_of(const Rational& r) {
    return static_cast<double>(r.above) / static_cast<double>(r.below);
}

Coefficient exact_coefficient(const Rational& r) {
    const Wide value = Wide{static_cast<double>(r.above)} / Wide{static_cast<double>(r.below)};
    return {value, r, kLastDigits * std::fabs(value.high)};
}

Coefficient constant(double value, const std::optional<Rational>& exact = std::nullopt) {
    if (exact) return exact_coefficient(*exact);
    return {{value}, std::nullopt, std::numeric_limits<double>::epsilon() * std::fabs(value)};
}

const Coefficient kZero = constant(0, Rational{0, 1, false});
const Coefficient kOne = constant(1, Rational{1, 1, false});

// A number that the sheet calculated, exactly if it is a fraction, as >Frac finds them.
std::optional<Rational> rational_of(double value) {
    const std::optional<expr::Fraction> fraction = expr::find_fraction(value);
    if (!fraction) return std::nullopt;
    return Rational{fraction->numerator, fraction->denominator, false};
}

// Whether a number was too large for a double on the way, or so small that it became 0
bool is_lost(const Coefficient& c) {
    return !std::isfinite(c.value.high) || !std::isfinite(c.error);
}

bool is_lost(const Polynomial& p) {
    return std::ranges::any_of(p, [](const Coefficient& c) { return is_lost(c); });
}

bool is_zero(const Coefficient& c) {
    if (c.exact) return c.exact->above == 0;
    return !is_lost(c) && std::fabs(c.value.high) <= 10 * c.error;
}

// What is known of a product or quotient of two numbers: nothing if it is 0, but they are not.
Coefficient calculated(Wide value, double error, bool is_0) {
    if (value.high == 0 && !is_0) error = std::numeric_limits<double>::infinity();
    return {value, std::nullopt, error};
}

Coefficient sum(const Coefficient& a, const Coefficient& b) {
    if (a.exact && b.exact) {
        if (const auto exact = plus(*a.exact, *b.exact)) return exact_coefficient(*exact);
    }
    const double size = std::fabs(a.value.high) + std::fabs(b.value.high);
    return {a.value + b.value, std::nullopt, a.error + b.error + kLastDigits * size};
}

Coefficient product(const Coefficient& a, const Coefficient& b) {
    if (a.exact && b.exact) {
        if (const auto exact = rational::product(*a.exact, *b.exact)) {
            return exact_coefficient(*exact);
        }
    }
    const Wide value = a.value * b.value;
    const double error = std::fabs(a.value.high) * b.error + std::fabs(b.value.high) * a.error +
                         kLastDigits * std::fabs(value.high);
    return calculated(value, error, a.value.high == 0 || b.value.high == 0);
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

Polynomial negative(Polynomial p) {
    for (Coefficient& c : p) c = negative(c);
    return p;
}

Coefficient first_of(const Polynomial& p) { return p.empty() ? kZero : p.front(); }

// Divided by a number that is not 0
Polynomial quotient(Polynomial above, const Coefficient& d) {
    const double size = std::fabs(d.value.high);
    for (Coefficient& c : above) {
        if (c.exact && d.exact) {
            if (const auto exact = rational::quotient(*c.exact, *d.exact)) {
                c = exact_coefficient(*exact);
                continue;
            }
        }
        const Wide value = c.value / d.value;
        const double error = std::fabs(value.high) * (d.error / size + kLastDigits);
        c = calculated(value, c.error / size + error, c.value.high == 0);
    }
    return trimmed(std::move(above));
}

// A polynomial whose numbers can be complex: re + im·i.
struct Expanded {
    Polynomial re{};
    Polynomial im{};

    std::size_t size() const { return std::max(re.size(), im.size()); }  // the degree and 1, or 0
    bool is_number() const { return size() <= 1; }
    bool is_real() const { return im.empty(); }
    Complex number() const { return {first_of(re).value.high, first_of(im).value.high}; }
};

bool is_lost(const Expanded& p) { return is_lost(p.re) || is_lost(p.im); }

Expanded sum(const Expanded& a, const Expanded& b) { return {sum(a.re, b.re), sum(a.im, b.im)}; }
Expanded negative(const Expanded& a) { return {negative(a.re), negative(a.im)}; }

std::optional<Expanded> product(const Expanded& a, const Expanded& b) {
    const auto re = product(a.re, b.re);
    const auto less = product(a.im, b.im);
    const auto im = product(a.re, b.im);
    const auto more = product(a.im, b.re);
    if (!re || !less || !im || !more) return std::nullopt;
    if (less->empty() && im->empty() && more->empty()) return Expanded{*re, {}};
    return Expanded{sum(*re, negative(*less)), sum(*im, *more)};
}

// p times 2^exponent, without exact numbers
Polynomial scaled(Polynomial p, int exponent) {
    for (Coefficient& c : p) {
        c = {{std::ldexp(c.value.high, exponent), std::ldexp(c.value.low, exponent)},
             std::nullopt,
             std::ldexp(c.error, exponent)};
    }
    return p;
}

// Divided by a number that is not 0
Expanded quotient(const Expanded& above, const Expanded& below) {
    const Coefficient re = first_of(below.re);
    if (below.is_real()) return {quotient(above.re, re), quotient(above.im, re)};
    const Coefficient im = first_of(below.im);
    const double size = std::max(std::fabs(re.value.high), std::fabs(im.value.high));
    if ((!re.exact || !im.exact) && size > 0 && std::isfinite(size) && std::ilogb(size) != 0) {
        const int k = -std::ilogb(size);  // the square of 10^-200 would be 0
        return quotient(Expanded{scaled(above.re, k), scaled(above.im, k)},
                        Expanded{scaled(below.re, k), scaled(below.im, k)});
    }
    const Expanded turned = *product(above, Expanded{below.re, negative(below.im)});
    const Coefficient square = sum(product(re, re), product(im, im));
    return {quotient(turned.re, square), quotient(turned.im, square)};
}

// An expression as a polynomial in the unknown. Nothing if it is none, as sin(x) and 2^x.
using Expansion = std::optional<Expanded>;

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

// Writes an expression as a polynomial in the unknown, if it is one, such as (x + 1)^2 - x. With
// `complex`, there is an i in it.
class Expander {
  public:
    Expander(expr::AngleMode angle_mode, bool complex)
        : angle_mode_(angle_mode), complex_(complex) {}

    Expansion expand(const ExpressionPtr& pointer, const Binding* binding) {
        const Expression& e = *pointer;
        switch (e.kind) {
            case Kind::Number: {
                std::optional<Rational> exact = exact_number(e.name, e.value);
                if (!exact) exact = rational_of(e.value);
                return Expanded{trimmed({constant(e.value, exact)})};
            }
            case Kind::Constant:  // π and e
                return Expanded{trimmed({constant(e.value)})};
            case Kind::Ans:
            case Kind::Variable:
                return number({e.value, 0});
            case Kind::Complex:
                return number({e.value, e.imaginary});
            case Kind::Parameter:
                if (binding == nullptr) return Expanded{{kZero, kOne}};  // the unknown
                return argument_of(*binding);
            case Kind::Negate: {
                const Expansion inner = expand(e.parts[0], binding);
                return inner ? Expansion(negative(*inner)) : inner;
            }
            case Kind::Add:
            case Kind::Subtract:
            case Kind::Multiply: {
                const Expansion a = expand(e.parts[0], binding);
                if (!a) return a;
                const Expansion b = expand(e.parts[1], binding);
                if (!b) return b;
                if (e.kind == Kind::Multiply) return product(*a, *b);
                return sum(*a, e.kind == Kind::Subtract ? negative(*b) : *b);
            }
            case Kind::Divide:
                return quotient(pointer, binding);
            case Kind::Power:
                return power(pointer, binding);
            case Kind::Builtin:
            case Kind::Special:
                return evaluated(pointer, binding);
            case Kind::Call: {
                const Binding inner{.argument = &e.parts[0], .outer = binding};
                return expand(e.parts[1], &inner);
            }
            case Kind::Derivative:  // the sheet puts what they are in their place first
            case Kind::Integral:
            case Kind::Column:  // only in tables
            case Kind::List:
            case Kind::Dots:
            case Kind::Index:
            case Kind::NamedList:
            case Kind::NamedMatrix:
                return std::nullopt;
        }
        return std::nullopt;  // not reached
    }

    // What a parameter stands for, as a polynomial.
    Expansion argument_of(const Binding& binding) {
        if (!binding.expanded) binding.expanded = expand(*binding.argument, binding.outer);
        return *binding.expanded;
    }

  private:
    // One that the sheet calculated
    static Expanded number(const Complex& z) {
        return {trimmed({constant(z.re, rational_of(z.re))}),
                trimmed({constant(z.im, rational_of(z.im))})};
    }

    Expansion quotient(const ExpressionPtr& pointer, const Binding* binding) {
        const Expansion above = expand(pointer->parts[0], binding);
        if (!above) return above;
        const Expansion below = expand(pointer->parts[1], binding);
        if (!below) return below;
        if (!below->is_number()) return std::nullopt;                // 1/x
        if (below->size() == 0) return evaluated(pointer, binding);  // the evaluator says why not
        return sheet::quotient(*above, *below);
    }

    Expansion power(const ExpressionPtr& pointer, const Binding* binding) {
        const Expansion exponent = expand(pointer->parts[1], binding);
        if (!exponent) return exponent;
        if (!exponent->is_number()) return std::nullopt;  // 2^x
        const Expansion base = expand(pointer->parts[0], binding);
        if (!base) return base;
        const Coefficient k = first_of(exponent->re);
        const double n = k.value.high;
        const bool whole =
            exponent->is_real() && (k.exact ? k.exact->below == 1 : std::trunc(n) == n);
        if (base->is_number()) {  // 2^10, 3^-2 and (1 + i)^4 exactly; (-8)^(1/3), 2^0.5
            const std::optional<Expanded> exact = whole ? whole_power(*base, n) : std::nullopt;
            return exact ? exact : evaluated(pointer, binding);
        }
        if (!whole || n < 0) return std::nullopt;  // x^0.5, x^-1
        if (n * static_cast<double>(base->size() - 1) > static_cast<double>(kMostDegree)) {
            return std::nullopt;
        }
        Expanded result{{kOne}};
        for (int i = 0; i < static_cast<int>(n); ++i) result = *product(result, *base);
        return result;
    }

    // A number to a whole power, if that can be calculated exactly
    static std::optional<Expanded> whole_power(const Expanded& base, double n) {
        if (base.is_real()) {
            const Coefficient b = first_of(base.re);
            if (std::fabs(n) > 1000 || !b.exact || (n < 0 && b.exact->above == 0)) {
                return std::nullopt;
            }
            const auto exact = rational::power(*b.exact, static_cast<std::int64_t>(n));
            if (!exact) return std::nullopt;
            return Expanded{trimmed({exact_coefficient(*exact)})};
        }
        if (std::fabs(n) > 100) return std::nullopt;
        Expanded result{{kOne}};
        for (int i = 0; i < static_cast<int>(std::fabs(n)); ++i) result = *product(result, base);
        for (const Polynomial* const part : {&result.re, &result.im}) {
            if (!first_of(*part).exact) return std::nullopt;
        }
        return n < 0 ? sheet::quotient(Expanded{{kOne}}, result) : result;
    }

    // A part that is a number, such as sqrt(2), calculated as the evaluator does.
    Expansion evaluated(const ExpressionPtr& pointer, const Binding* binding) {
        Complex parameter;
        if (has_parameter(*pointer)) {
            if (binding == nullptr) return std::nullopt;  // the unknown inside sin, sqrt …
            const Expansion argument = argument_of(*binding);
            if (!argument) return argument;
            if (!argument->is_number()) return std::nullopt;
            parameter = argument->number();
        }
        if (complex_) {
            const auto value = calculate_complex(*pointer, angle_mode_, parameter).value;
            return value ? Expansion(number(value->value)) : std::nullopt;
        }
        const auto value = evaluate(Prepared{.expression = pointer}, angle_mode_, parameter.re);
        return value ? Expansion(number({*value, 0})) : std::nullopt;
    }

    expr::AngleMode angle_mode_;
    bool complex_;
};

double at(const Polynomial& p, double x) {
    Wide y;
    for (std::size_t i = p.size(); i-- > 0;) y = y * Wide{x} + p[i].value;
    return y.high;
}

// How far at(p, x) can be from the exact value.
double error_at(const Polynomial& p, double x) {
    double error = 0;
    for (std::size_t i = p.size(); i-- > 0;) {
        const double size = std::fabs(p[i].value.high);
        error = error * std::fabs(x) + p[i].error + 32 * kLastDigits * size;
    }
    return error;
}

// The sign of p(x), or 0 if it is not known.
int sign_at(const Polynomial& p, double x) {
    const double y = at(p, x);
    if (std::fabs(y) <= error_at(p, x)) return 0;
    return y < 0 ? -1 : 1;
}

Polynomial slope_of(const Polynomial& p) {
    Polynomial slope;
    for (std::size_t i = 1; i < p.size(); ++i) {
        const double n = static_cast<double>(i);
        slope.push_back({p[i].value * Wide{n}, std::nullopt, p[i].error * n});
    }
    return slope;
}

// The real roots of a x^2 + b x + c, sorted: a discriminant that is 0 but for rounding is 0. The
// formula is the one that does not lose digits when b^2 is much larger than 4ac.
std::vector<double> quadratic_roots(const Coefficient& a, const Coefficient& b,
                                    const Coefficient& c) {
    const Coefficient four_ac = product(constant(4, Rational{4, 1, false}), product(a, c));
    const Coefficient discriminant = sum(product(b, b), negative(four_ac));
    if (is_zero(discriminant)) return {(-b.value / (Wide{2} * a.value)).high};
    if (discriminant.value.high < 0) return {};
    const Wide root = square_root(discriminant.value);
    const Wide q = (b.value + (b.value.high < 0 ? -root : root)) * Wide{-0.5};
    std::vector<double> roots{(q / a.value).high, (c.value / q).high};
    std::ranges::sort(roots);
    return roots;
}

// All roots are between this and minus this (M. Fujiwara, 1916).
double bound_of_roots(const Polynomial& p) {
    const std::size_t n = p.size() - 1;
    double bound = std::numeric_limits<double>::min();
    for (std::size_t i = 0; i < n; ++i) {
        const double ratio = std::fabs(p[i].value.high / p[n].value.high);
        bound = std::max(bound, 2.01 * std::pow(ratio, 1 / static_cast<double>(n - i)));
    }
    return bound;
}

// About how large the largest root is: 2 to this power. The terms with coefficients c and d of x^i
// and x^n are equal at the (n - i)-th root of |c/d|.
int exponent_of_roots(const Polynomial& p) {
    const std::size_t n = p.size() - 1;
    std::optional<int> most;
    for (std::size_t i = 0; i < n; ++i) {
        if (p[i].value.high == 0) continue;
        const int ratio = std::ilogb(p[i].value.high) - std::ilogb(p[n].value.high);
        const int exponent = ratio / static_cast<int>(n - i);
        most = std::max(most.value_or(exponent), exponent);
    }
    return most.value_or(0);
}

// p for u = x / 2^k, times a power of 2 that makes its largest coefficient about 1. No digit
// changes, and no number on the way gets too large or too small for a double, as the square of
// 10^-200 does.
Polynomial in_units(const Polynomial& p, int k) {
    std::optional<int> most;
    for (std::size_t i = 0; i < p.size(); ++i) {
        if (p[i].value.high == 0) continue;
        const int exponent = std::ilogb(p[i].value.high) + static_cast<int>(i) * k;
        most = std::max(most.value_or(exponent), exponent);
    }
    Polynomial scaled;
    for (std::size_t i = 0; i < p.size(); ++i) {
        const int shift = static_cast<int>(i) * k - most.value_or(0);
        const Wide value{std::ldexp(p[i].value.high, shift), std::ldexp(p[i].value.low, shift)};
        scaled.push_back({value, std::nullopt, std::ldexp(p[i].error, shift)});
    }
    return scaled;
}

// Where the polynomial changes sign between a and b, which have values of opposite signs.
double halve(const Polynomial& p, double a, double b) {
    // Halving comes close to 0 but not to it.
    if (a < 0 && 0 < b && p[0].value.high == 0) return 0;
    double ya = at(p, a);
    for (int i = 0; i < 2000; ++i) {
        const double middle = a + (b - a) / 2;
        if (middle <= a || middle >= b) break;
        const double y = at(p, middle);
        if (y == 0) return middle;
        if ((y < 0) == (ya < 0)) {
            a = middle;
            ya = y;
        } else {
            b = middle;
        }
    }
    return std::fabs(at(p, a)) <= std::fabs(at(p, b)) ? a : b;
}

// The real roots of a polynomial of degree 1 or more, sorted, each once. Between two neighboring
// roots of the derivative the polynomial only goes up or only down, so it has at most one root
// there. If it is `square_free` (it has no root twice), a root is always a change of sign;
// otherwise a root of the derivative where it is 0 but for rounding is a root too, as for
// x^4 - 4x^2 + 4 = (x^2 - 2)^2.
std::vector<double> real_roots(const Polynomial& p, bool square_free) {
    const std::size_t n = p.size() - 1;
    if (n == 1) return {(-p[0].value / p[1].value).high};
    if (n == 2) return quadratic_roots(p[2], p[1], p[0]);
    const std::vector<double> turns = real_roots(slope_of(p), false);
    const double bound = bound_of_roots(p);
    std::vector<double> ends{-bound};
    for (const double turn : turns) {
        if (-bound < turn && turn < bound) ends.push_back(turn);
    }
    ends.push_back(bound);
    std::vector<double> roots;
    for (std::size_t i = 0; i + 1 < ends.size(); ++i) {
        const double ya = at(p, ends[i]);
        const double yb = at(p, ends[i + 1]);
        if (ya == 0) {
            roots.push_back(ends[i]);
        } else if (yb != 0 && (ya < 0) != (yb < 0)) {
            roots.push_back(halve(p, ends[i], ends[i + 1]));
        }
    }
    if (!square_free) {
        for (const double turn : turns) {
            if (sign_at(p, turn) == 0) roots.push_back(turn);
        }
    }
    std::ranges::sort(roots);
    std::vector<double> kept;
    for (const double root : roots) {
        if (kept.empty() ||
            root - kept.back() > 1e-12 * std::max(std::fabs(root), std::fabs(kept.back()))) {
            kept.push_back(root);
        }
    }
    return kept;
}

// Whether at least 11 digits of a root are right: whether p has another sign a little to the left
// of it than to the right, or, for a root that it has twice, whether its derivative has. If not,
// the terms cancel so much that 30 digits are not enough, as those of (x - 20)^20 = 3, up to 10^32.
bool is_accurate(const Polynomial& p, double root) {
    const double h = 1e-11 * std::fabs(root);
    if (h == 0) return true;
    Polynomial f = p;
    for (int times = 0; times < 4 && f.size() > 1; ++times) {
        const int before = sign_at(f, root - h);
        const int after = sign_at(f, root + h);
        if (before * after < 0) return true;
        if (before * after > 0) return false;
        f = slope_of(f);
    }
    return false;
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
// Nothing if they cannot be calculated accurately.
std::optional<std::vector<Solution>> numeric_roots(Polynomial p,
                                                   const std::optional<Exact>& distinct) {
    if (distinct) {
        p.clear();
        for (const Rational& r : *distinct) p.push_back(exact_coefficient(r));
    }
    for (const Coefficient& c : p) {
        if (!std::isfinite(c.value.high)) return std::nullopt;
    }
    const int k = exponent_of_roots(p);
    p = in_units(p, k);
    std::vector<Solution> roots;
    for (const double root : real_roots(p, distinct.has_value())) {
        const double x = std::ldexp(root, k);
        if (!is_accurate(p, root) || !std::isfinite(x)) return std::nullopt;
        roots.push_back({x});
    }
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

// ---- Solutions that are not real ----

// All roots of re + im·i, each once. Nothing if they cannot be calculated accurately.
std::optional<std::vector<Complex>> all_roots(const Expanded& p) {
    std::vector<ComplexCoefficient> numbers;
    for (std::size_t i = 0; i < p.size(); ++i) {
        const Coefficient& re = i < p.re.size() ? p.re[i] : kZero;
        const Coefficient& im = i < p.im.size() ? p.im[i] : kZero;
        numbers.push_back({re.value, im.value, re.error + im.error, re.exact, im.exact});
    }
    return complex_roots(std::move(numbers));
}

// By their angles, from 0 on, as the roots of z^3 = 8i are counted
void sort(std::vector<ComplexSolution>& solutions) {
    const auto place = [](const ComplexSolution& solution) {
        const auto [re, im] = solution.value;
        const double angle = std::atan2(im, re);
        const double turned = angle < 0 ? angle + 2 * std::numbers::pi : angle;
        return std::pair{std::round(turned * 1e9), std::hypot(re, im)};
    };
    std::ranges::sort(solutions, {}, place);
}

// The two roots of a parabola that is never 0: −b/2a ± √(−D)/2a i, exactly.
std::optional<ComplexSolution> exact_pair(const Exact& q) {
    const auto two_a = rational::product(q[2], Rational{2, 1, false});
    const auto middle = two_a ? rational::quotient(negated(q[1]), *two_a) : std::nullopt;
    const auto product = rational::quotient(q[0], q[2]);  // of the two
    const auto square = middle ? rational::product(*middle, *middle) : std::nullopt;
    if (!product || !square) return std::nullopt;
    const auto rest = plus(*product, negated(*square));  // the square of the part with i
    if (!rest || rest->above <= 0) return std::nullopt;
    const auto roots = exact_quadratic({negated(*rest), Rational{0, 1, false}, kOne.exact.value()});
    if (!roots) return std::nullopt;
    const Solution& im = roots->back();
    return ComplexSolution{.value = {value_of(*middle), im.value},
                           .exact_re = exact_fraction(*middle),
                           .exact_im = im.exact,
                           .both = true};
}

// The other solutions of a polynomial with real numbers, of which `solutions` has the real ones:
// they come in pairs a ± b i. `distinct` is the polynomial with each root once, if it is exact.
void add_pairs(Solutions& solutions, const Polynomial& p, const std::optional<Exact>& distinct) {
    solutions.has_complex = true;
    const std::vector<Solution>& real = solutions.list;
    std::optional<Exact> rest = distinct;
    if (real.size() == (rest ? rest->size() : p.size()) - 1) return;  // all are real
    for (const Solution& root : real) {
        if (!rest || !root.exact || root.exact->form != Form::Fraction) continue;
        rest = divided(*rest, Exact{Rational{-root.exact->whole, root.exact->below}, *kOne.exact});
    }
    if (rest && rest->size() == 3) {
        if (const auto pair = exact_pair(*rest)) return solutions.complex.push_back(*pair);
    }
    const auto roots = all_roots({p, {}});
    const auto is_real = [](const Complex& z) { return z.is_real(); };
    if (!roots ||
        std::ranges::count_if(*roots, is_real) != static_cast<std::ptrdiff_t>(real.size())) {
        solutions.has_complex = false;
        return;
    }
    for (const Complex& root : *roots) {
        if (root.im > 0) solutions.complex.push_back({.value = root, .both = true});
    }
    sort(solutions.complex);
}

// The solutions of p = 0, where some numbers of p are not real. Nothing if they cannot be
// calculated accurately.
std::optional<Solutions> solve_complex_polynomial(const Expanded& p, const Interval& range) {
    const auto roots = all_roots(p);
    if (!roots) return std::nullopt;
    Solutions solutions{.has_complex = true};
    const bool everywhere = !std::isfinite(range.from) && !std::isfinite(range.to);
    for (const Complex& root : *roots) {
        if (root.is_real()) {
            if (range.contains(root.re)) solutions.list.push_back({root.re});
        } else if (everywhere) {
            solutions.complex.push_back({.value = root});
        }
    }
    std::ranges::sort(solutions.list, {}, &Solution::value);
    sort(solutions.complex);
    const bool none = solutions.list.empty() && solutions.complex.empty();
    solutions.outcome = none ? Outcome::None : Outcome::Found;
    return solutions;
}

// The solutions of p = 0, where p is a polynomial with real numbers: exactly where they can be.
// Nothing if they cannot be calculated accurately from its coefficients.
std::optional<Solutions> solve_polynomial(const Polynomial& p, const Interval& range) {
    const std::optional<Exact> exact = exact_of(p);
    std::optional<Exact> distinct = exact ? square_free(*exact) : std::nullopt;
    if (exact && !distinct && exact->size() <= 3) distinct = exact;  // its numbers grew too large
    std::optional<std::vector<Solution>> found;
    if (distinct && distinct->size() == 2) found = exact_linear(*distinct);
    if (distinct && distinct->size() == 3) found = exact_quadratic(*distinct);
    if (!found) found = numeric_roots(p, distinct);
    if (!found) return std::nullopt;
    Solutions solutions{.outcome = found->empty() ? Outcome::NoReal : Outcome::Found,
                        .list = std::move(*found)};
    if (!std::isfinite(range.from) && !std::isfinite(range.to)) {
        add_pairs(solutions, p, distinct);
        return solutions;
    }
    std::erase_if(solutions.list, [&range](const Solution& s) { return !range.contains(s.value); });
    if (solutions.outcome == Outcome::Found && solutions.list.empty()) {
        solutions.outcome = Outcome::None;
    }
    return solutions;
}

std::optional<Solutions> solve_polynomial(const Expanded& p, const Interval& range) {
    if (p.size() == 0) return Solutions{.outcome = Outcome::Every, .has_complex = true};
    if (p.size() == 1) return Solutions{.outcome = Outcome::None, .has_complex = true};
    if (p.is_real()) return solve_polynomial(p.re, range);
    // 2i x^2 + 8i has the solutions of x^2 + 4.
    const auto number_at = [](const Polynomial& part, std::size_t i) {
        return i < part.size() ? trimmed({part[i]}) : Polynomial{};
    };
    const std::size_t last = p.size() - 1;
    const Expanded divided = quotient(p, {number_at(p.re, last), number_at(p.im, last)});
    if (divided.is_real() && divided.size() == p.size() && !is_lost(divided)) {
        return solve_polynomial(divided.re, range);
    }
    return solve_complex_polynomial(p, range);
}

// ---- Other equations ----

Prepared difference_of(const Prepared& left, const Prepared& right) {
    return {.expression = std::make_shared<const Expression>(
                Expression{.kind = Kind::Subtract, .parts = {left.expression, right.expression}}),
            .steps = left.steps + right.steps + 1,
            .depth = std::max(left.depth, right.depth) + 1,
            .complex = left.complex || right.complex};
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

// An equation that is neither a polynomial nor periodic: its solutions are searched for from -10
// to 10, -100 to 100 and -1000 to 1000, as far as that is in the range, and in all of a range with
// two ends; and then closer to some places and farther away (zeros_beside.hpp). `period` is the
// longest one of a sine, cosine or tangent in it, or 0: at least 150 of them are looked at, which
// in degrees go farther than 1000.
Solutions solve_numerically(const Prepared& left, const Prepared& right, const Prepared& difference,
                            double period, expr::AngleMode angle_mode, const Interval& range) {
    const std::optional<Prepared> slope = slope_of(difference, angle_mode);
    std::vector<double> widths{10, 100, 1000};
    for (const double periods : {15, 150}) {
        const double width = periods * period;
        if (width > 1.5 * widths.back()) widths.push_back(width);
    }
    std::vector<Search> searches;
    for (const double width : widths) {
        const double from = std::max(-width, range.from);
        const double to = std::min(width, range.to);
        // Not where the search of the whole range has about the same steps
        if (from < to && to - from < 0.4 * (range.to - range.from)) {
            searches.push_back({.from = from, .to = to, .count = 2001});
        }
    }
    if (range.bounded()) {
        searches.push_back({.from = range.from, .to = range.to, .count = 4001});
    }
    const Places places = places_to_look_at(difference, angle_mode, range.from, range.to);
    const Sides sides{left, right, difference, slope ? &*slope : nullptr};
    const Truth truth = truth_of(sides, angle_mode, places, range.from, range.to);
    if (truth == Truth::Everywhere) return {.outcome = Outcome::Every};
    if (truth == Truth::AlongAPiece) return {.outcome = Outcome::Along};
    std::vector<Piece> beside = pieces_beside(places, searches, range.from, range.to);
    std::vector<double> xs;
    for (std::size_t i = 0; i < searches.size(); ++i) {
        Zeros zeros =
            zeros_of(left, right, slope ? &*slope : nullptr, angle_mode, searches[i], beside);
        if (zeros.too_many) {
            if (zeros.xs.empty()) return {.outcome = Outcome::TooMany};
            auto solutions = solutions_among(zeros.xs, sides, angle_mode, places, searches,
                                             range.from, range.to);
            if (!solutions) return {.outcome = Outcome::TooMany};
            zeros.xs = std::move(*solutions);
        }
        xs.insert(xs.end(), zeros.xs.begin(), zeros.xs.end());
        beside.push_back({.from = searches[i].from, .to = searches[i].to});  // for the wider ones
    }
    const Zeros zeros = with_zeros_beside(distinct(std::move(xs)), sides, angle_mode, places,
                                          searches, range.from, range.to);
    if (zeros.too_many) return {.outcome = Outcome::TooMany};
    xs = zeros.xs;
    std::erase_if(xs, [&range](double x) { return !range.contains(x); });
    if (xs.size() > kMostSolutions) return {.outcome = Outcome::TooMany};
    if (xs.empty()) return {.outcome = Outcome::None};
    Solutions solutions{.outcome = Outcome::Found};
    for (const double x : xs) {
        const bool rounded = std::ranges::find(zeros.rounded, x) != zeros.rounded.end();
        solutions.list.push_back({.value = x, .is_rounded = rounded});
    }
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
    // The longest one of those of a x + b, also if the unknown is elsewhere too; 0 if there is
    // none.
    double longest() const { return periods_.empty() ? 0 : std::ranges::max(periods_); }

  private:
    void walk(const ExpressionPtr& pointer, const Binding* binding) {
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
            if (!argument || argument->size() > 2 || !argument->is_real() || is_lost(*argument)) {
                periodic_ = false;
                walk(e.parts[0], binding);
            } else if (argument->size() == 2) {
                const double turn =
                    angle_mode_ == expr::AngleMode::Degrees ? 360 : 2 * std::numbers::pi;
                const double frequency = std::fabs(argument->re.back().value.high);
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
    const Search search{
        .from = -margin, .to = period + margin, .count = static_cast<std::size_t>(count)};
    const Places places = places_to_look_at(difference, angle_mode, search.from, search.to);
    const Sides sides{left, right, difference, slope ? &*slope : nullptr};
    const Truth truth = truth_of(sides, angle_mode, places, search.from, search.to);
    if (truth == Truth::Everywhere) return Solutions{.outcome = Outcome::Every};
    if (truth == Truth::AlongAPiece) return Solutions{.outcome = Outcome::Along};
    Zeros zeros = zeros_of(left, right, slope ? &*slope : nullptr, angle_mode, search,
                           pieces_beside(places, {search}, search.from, search.to));
    if (zeros.too_many) return Solutions{.outcome = Outcome::TooMany};
    zeros = with_zeros_beside(distinct(std::move(zeros.xs)), sides, angle_mode, places, {search},
                              search.from, search.to);
    if (zeros.too_many) return Solutions{.outcome = Outcome::TooMany};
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
            // An end of the range that is a solution but for rounding, as 2π for sin(x) = 0. The
            // solution 0 is exact.
            for (const double end : {range.from, range.to}) {
                const double close = kRelative * std::max(period, std::fabs(end));
                if (value != 0 && std::fabs(value - end) <= close) value = end;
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

// ---- Units ----

// An equation for u = x / unit. How far the searches look, and what they take for rounding, is
// meant for solutions that are about 1 apart or more; those of sin(10^9 x) = 0.5 are 10^-9 apart.
// The unit is a power of 2, so no digit changes.
struct InUnits {
    double unit = 1;
    Prepared left;
    Prepared right;
    Prepared difference;
    Interval range;

    // `size` is about how large x is, or how far apart the solutions are.
    InUnits(const Prepared& left_of_x, const Prepared& right_of_x, const Prepared& difference_of_x,
            const Interval& range_of_x, double size)
        : left(left_of_x), right(right_of_x), difference(difference_of_x), range(range_of_x) {
        if (size >= 0.01 || !std::isnormal(size)) return;
        unit = std::ldexp(1.0, std::ilogb(size));
        for (Prepared* side : {&left, &right, &difference}) *side = of_u(*side);
        for (double* end : {&range.from, &range.to}) {
            constexpr double kMax = std::numeric_limits<double>::max();
            if (std::isfinite(*end)) *end = std::clamp(*end / unit, -kMax, kMax);
        }
    }

    Solutions for_x(Solutions solutions) const {
        for (Solution& solution : solutions.list) {
            solution.value *= unit;
            solution.period *= unit;
        }
        return solutions;
    }

  private:
    Prepared of_u(const Prepared& of_x) const {
        const auto part = [](Expression e) {
            return std::make_shared<const Expression>(std::move(e));
        };
        const ExpressionPtr x =
            part({.kind = Kind::Multiply,
                  .parts = {part({.value = unit}), part({.kind = Kind::Parameter})}});
        return measure(part({.kind = Kind::Call, .parts = {x, of_x.expression}}));
    }
};

// ---- Rows ----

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

Solutions solve(const Prepared& left, const Prepared& right, expr::AngleMode angle_mode,
                const Interval& range) {
    const Prepared difference = difference_of(left, right);
    Expander expander(angle_mode, difference.complex);
    const Expansion polynomial = expander.expand(difference.expression, nullptr);
    const bool lost = polynomial && is_lost(*polynomial);
    if (polynomial && !lost) {
        if (std::optional<Solutions> found = solve_polynomial(*polynomial, range)) {
            found->polynomial = true;
            return *found;
        }
    }
    // The search below needs values with all their digits (near.hpp), and |x + 2i| has none.
    if (difference.complex || lost) {
        return {.outcome = Outcome::NotSolved, .polynomial = polynomial.has_value()};
    }

    PeriodFinder finder(expander, angle_mode);
    std::optional<Solutions> solutions;
    if (const std::optional<double> period = finder.period_of(difference.expression)) {
        const InUnits e(left, right, difference, range, *period);
        solutions = solve_periodic(e.left, e.right, e.difference, *period / e.unit,
                                   finder.shortest() / e.unit, angle_mode, e.range);
        if (solutions) solutions = e.for_x(std::move(*solutions));
        // Too many in one period, as for sin(x) + sin(100x) = 0.5: within a range, they are
        // searched for as for other equations.
        if (solutions && solutions->outcome == Outcome::TooMany && range.bounded()) {
            solutions.reset();
        }
    }
    if (!solutions) {
        // In a range that is wide, or has no end, solutions can still be about 1 apart.
        const double size = std::min(1.0, std::max(std::fabs(range.from), std::fabs(range.to)));
        const InUnits e(left, right, difference, range, size);
        solutions = e.for_x(solve_numerically(e.left, e.right, e.difference,
                                              finder.longest() / e.unit, angle_mode, e.range));
    }
    return *solutions;
}

ShownValue check(const Prepared& left, const Prepared& right, expr::AngleMode angle_mode) {
    const auto value_of_side = [angle_mode](const Prepared& side) {
        if (const auto value = evaluate(side, angle_mode)) return Complex{*value, 0};
        return evaluate_complex(side, angle_mode).value_or(ComplexValue{}).value;
    };
    const Complex a = value_of_side(left);
    const Complex b = value_of_side(right);
    const Prepared both = difference_of(left, right);
    Expander expander(angle_mode, both.complex);
    const Expansion difference = expander.expand(both.expression, nullptr);
    const bool equal = difference
                           ? difference->size() == 0  // 0 but for rounding
                           : std::hypot(a.re - b.re, a.im - b.im) <=
                                 kRelative * (std::hypot(a.re, a.im) + std::hypot(b.re, b.im));
    if (equal) return shown_words("true");
    const auto shown = [](const Complex& z) {
        return z.is_real() ? shown_value(z.re, true) : *shown_complex({.value = z}, true);
    };
    ShownValue first = shown(a);
    ShownValue second = shown(b);
    if (first.text == second.text)
        return shown_words("true, but for rounding");  // 1/3 = 0.3333333333
    return {.formula = row({{.kind = FormulaKind::Text, .text = "false: "},
                            std::move(first.formula),
                            sign("≠"),
                            std::move(second.formula)}),
            .text = "false: " + first.text + " ≠ " + second.text,
            .copies = {}};
}

std::vector<ShownValue> solution_rows(const Solutions& solutions, std::string_view unknown,
                                      bool decimal) {
    switch (solutions.outcome) {
        case Outcome::None:
            return {shown_words("No solution")};
        case Outcome::Every:
            return {shown_words(std::format("Every {} is a solution", unknown))};
        case Outcome::TooMany:
        case Outcome::Along:
        case Outcome::NotSolved:
            return {};
        case Outcome::NoReal:
        case Outcome::Found:
            break;
    }
    std::vector<ShownValue> rows;
    if (solutions.outcome == Outcome::NoReal) rows.push_back(shown_words("No real solution"));
    bool periodic = false;
    const std::size_t shown = std::min(solutions.list.size(), kShownSolutions);
    for (std::size_t i = 0; i < shown; ++i) {
        const Solution& solution = solutions.list[i];
        periodic = periodic || solution.period != 0;
        ShownValue value = solution.period == 0
                               ? shown_value(solution.value, decimal || solution.is_rounded,
                                             nullptr, decimal ? std::nullopt : solution.exact)
                               : periodic_value(solution, decimal);
        if (value.copies.empty()) value.copies = {std::format("{} = {}", unknown, value.text)};
        rows.push_back(with_name(unknown, std::move(value)));
    }
    std::size_t more = solutions.list.size() - shown;
    for (std::size_t i = 0; i < solutions.complex.size(); ++i) {
        const ComplexSolution& solution = solutions.complex[i];
        if (shown + i >= kShownSolutions) {
            more += solution.count();
            continue;
        }
        const ComplexParts parts{solution.value, solution.exact_re, solution.exact_im,
                                 solution.both};
        rows.push_back(with_name(unknown, *shown_complex(parts, decimal)));
    }
    if (more > 0) rows.push_back(shown_words(std::format("and {} more", more)));
    if (periodic) {
        rows.push_back({.formula = row({name_formula("k"), sign("∈"), number_text("ℤ")}),
                        .text = "k ∈ ℤ",
                        .copies = {}});
    }
    return rows;
}

}  // namespace calc::sheet
