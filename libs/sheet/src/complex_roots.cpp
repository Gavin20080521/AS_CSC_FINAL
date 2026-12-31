#include "complex_roots.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <limits>
#include <numbers>
#include <numeric>
#include <utility>

namespace calc::sheet {
namespace {

using expr::Wide;
using rational::Rational;

// Calculating with Wide numbers changes their last digits by this times their size, or less.
constexpr double kLastDigits = 0x1p-98;

// ---- Complex numbers with 30 digits ----

struct WideComplex {
    Wide re{};
    Wide im{};
};

WideComplex operator+(const WideComplex& a, const WideComplex& b) {
    return {a.re + b.re, a.im + b.im};
}
WideComplex operator-(const WideComplex& a, const WideComplex& b) {
    return {a.re - b.re, a.im - b.im};
}
WideComplex operator*(const WideComplex& a, const WideComplex& b) {
    return {a.re * b.re - a.im * b.im, a.re * b.im + a.im * b.re};
}
WideComplex operator/(const WideComplex& a, const WideComplex& b) {
    const Wide square = b.re * b.re + b.im * b.im;
    return {(a.re * b.re + a.im * b.im) / square, (a.im * b.re - a.re * b.im) / square};
}
double size_of(const WideComplex& z) { return std::hypot(z.re.high, z.im.high); }

// One of its two square roots
WideComplex square_root(const WideComplex& z) {
    const double size = size_of(z);
    if (size == 0) return {};
    const bool right = z.re.high >= 0;
    const Wide modulus = expr::square_root(z.re * z.re + z.im * z.im);
    const Wide first = expr::square_root((modulus + (right ? z.re : -z.re)) * Wide{0.5});
    const Wide second = z.im / (first * Wide{2});
    return right ? WideComplex{first, second} : WideComplex{second, first};
}

// ---- Exact complex numbers, for roots that a polynomial has twice ----

struct Gaussian {
    Rational re{};
    Rational im{};
};
using Exact = std::vector<Gaussian>;

bool is_zero(const Gaussian& a) { return a.re.above == 0 && a.im.above == 0; }

std::optional<Gaussian> difference(const Gaussian& a, const Gaussian& b) {
    const auto re = plus(a.re, negated(b.re));
    const auto im = plus(a.im, negated(b.im));
    if (!re || !im) return std::nullopt;
    return Gaussian{*re, *im};
}

std::optional<Gaussian> product(const Gaussian& a, const Gaussian& b) {
    const auto part = [](const Rational& p, const Rational& q, const Rational& r,
                         const Rational& s) -> std::optional<Rational> {
        const auto first = rational::product(p, q);
        const auto second = rational::product(r, s);
        return first && second ? plus(*first, *second) : std::nullopt;
    };
    const auto re = part(a.re, b.re, negated(a.im), b.im);
    const auto im = part(a.re, b.im, a.im, b.re);
    if (!re || !im) return std::nullopt;
    return Gaussian{*re, *im};
}

std::optional<Gaussian> quotient(const Gaussian& a, const Gaussian& b) {
    const auto above = product(a, {b.re, negated(b.im)});
    const auto below = product(b, {b.re, negated(b.im)});  // |b|^2
    if (!above || !below) return std::nullopt;
    const auto re = rational::quotient(above->re, below->re);
    const auto im = rational::quotient(above->im, below->re);
    if (!re || !im) return std::nullopt;
    return Gaussian{*re, *im};
}

// a = b · quotient + rest. Nothing if a number gets too large for Rational.
struct Division {
    Exact quotient{};
    Exact rest{};
};
std::optional<Division> divided(Exact a, const Exact& b) {
    Division division;
    if (a.size() >= b.size()) division.quotient.resize(a.size() - b.size() + 1);
    while (a.size() >= b.size()) {
        const auto factor = quotient(a.back(), b.back());
        if (!factor) return std::nullopt;
        const std::size_t shift = a.size() - b.size();
        division.quotient[shift] = *factor;
        for (std::size_t i = 0; i + 1 < b.size(); ++i) {
            const auto part = product(*factor, b[i]);
            const auto rest = part ? difference(a[shift + i], *part) : std::nullopt;
            if (!rest) return std::nullopt;
            a[shift + i] = *rest;
        }
        a.pop_back();
    }
    while (!a.empty() && is_zero(a.back())) a.pop_back();
    division.rest = std::move(a);
    return division;
}

std::optional<Exact> derivative(const Exact& p) {
    Exact slope;
    for (std::size_t i = 1; i < p.size(); ++i) {
        const auto term = product(p[i], {Rational{static_cast<std::int64_t>(i)}, Rational{}});
        if (!term) return std::nullopt;
        slope.push_back(*term);
    }
    return slope;
}

// ---- Polynomials modulo a prime ----

// Euclid's algorithm finds what a polynomial has in common with its derivative, but the numbers on
// the way there soon get too long, even if those of the result are short. So it is done modulo a
// prime, where all numbers are short, and only the result is made exact and checked.
__extension__ typedef unsigned __int128 Product;              // no standard type is long enough
constexpr std::uint64_t kPrime = 4'611'686'018'427'387'817;   // 2^62 - 87
constexpr std::uint64_t kModularI = 120'863'620'846'201'794;  // its square is -1
using Modular = std::vector<std::uint64_t>;

std::uint64_t modular_product(std::uint64_t a, std::uint64_t b) {
    return static_cast<std::uint64_t>(Product{a} * b % kPrime);
}
std::uint64_t modular_sum(std::uint64_t a, std::uint64_t b) { return (a + b) % kPrime; }
std::uint64_t modular_difference(std::uint64_t a, std::uint64_t b) {
    return modular_sum(a, kPrime - b);
}
std::uint64_t modular_inverse(std::uint64_t a) {  // a^(kPrime - 2)
    std::uint64_t result = 1;
    for (std::uint64_t exponent = kPrime - 2; exponent > 0; exponent /= 2) {
        if (exponent % 2 != 0) result = modular_product(result, a);
        a = modular_product(a, a);
    }
    return result;
}

// p with `i` in the place of i
Modular modular(const Exact& p, std::uint64_t i) {
    const auto of = [](const Rational& r) {
        const auto above = static_cast<std::uint64_t>(std::llabs(r.above));
        const std::uint64_t size =
            modular_product(above, modular_inverse(static_cast<std::uint64_t>(r.below)));
        return r.above < 0 ? modular_difference(0, size) : size;
    };
    Modular result;
    for (const Gaussian& c : p) {
        result.push_back(modular_sum(of(c.re), modular_product(of(c.im), i)));
    }
    return result;
}

struct ModularDivision {
    Modular quotient{};
    Modular rest{};
};
ModularDivision divided(Modular a, const Modular& b) {
    ModularDivision division;
    if (a.size() >= b.size()) division.quotient.resize(a.size() - b.size() + 1);
    const std::uint64_t inverse = modular_inverse(b.back());
    while (a.size() >= b.size()) {
        const std::size_t shift = a.size() - b.size();
        const std::uint64_t factor = modular_product(a.back(), inverse);
        division.quotient[shift] = factor;
        for (std::size_t i = 0; i < b.size(); ++i) {
            a[shift + i] = modular_difference(a[shift + i], modular_product(factor, b[i]));
        }
        while (!a.empty() && a.back() == 0) a.pop_back();
    }
    division.rest = std::move(a);
    return division;
}

// The polynomial with each of its roots once, and 1 as its last number. Not empty.
Modular square_free(const Modular& p) {
    Modular slope;
    for (std::size_t i = 1; i < p.size(); ++i) slope.push_back(modular_product(p[i], i));
    while (!slope.empty() && slope.back() == 0) slope.pop_back();
    Modular common = p;
    while (!slope.empty()) common = std::exchange(slope, divided(common, slope).rest);
    Modular result = divided(p, common).quotient;
    const std::uint64_t inverse = modular_inverse(result.back());
    for (std::uint64_t& c : result) c = modular_product(c, inverse);
    return result;
}

// The fraction a/b that this is, if both are small (P. S. Wang, 1981).
std::optional<Rational> fraction_of(std::uint64_t value) {
    constexpr std::int64_t kSmall = 1'518'500'249;  // the root of kPrime/2
    auto [before, above] =
        std::pair(static_cast<std::int64_t>(kPrime), static_cast<std::int64_t>(value));
    auto [below_before, below] = std::pair(std::int64_t{0}, std::int64_t{1});
    while (above > kSmall) {
        const std::int64_t times = before / above;
        before = std::exchange(above, before - times * above);
        below_before = std::exchange(below, below_before - times * below);
    }
    if (std::llabs(below) > kSmall) return std::nullopt;
    return rational::fraction(above, below, false);
}

// The polynomial with each of its roots once.
std::optional<Exact> square_free(const Exact& p) {
    // The prime can only make roots equal that are not, so if there are as many as before, there
    // was none twice.
    const Modular first = square_free(modular(p, kModularI));
    if (first.size() == p.size()) return p;
    const Modular second = square_free(modular(p, kPrime - kModularI));
    if (first.size() != second.size()) return std::nullopt;
    Exact found;
    const std::uint64_t half = modular_inverse(2);
    const std::uint64_t half_over_i = modular_inverse(modular_product(2, kModularI));
    for (std::size_t k = 0; k < first.size(); ++k) {
        const auto re = fraction_of(modular_product(modular_sum(first[k], second[k]), half));
        const auto im =
            fraction_of(modular_product(modular_difference(first[k], second[k]), half_over_i));
        if (!re || !im) return std::nullopt;
        found.push_back({*re, *im});
    }
    // Its roots are roots of p, and what is left of p is a part of the derivative: so it is right.
    const auto others = divided(p, found);
    const auto slope = derivative(p);
    if (!others || !others->rest.empty() || !slope) return std::nullopt;
    const auto rest = divided(*slope, others->quotient);
    if (!rest || !rest->rest.empty()) return std::nullopt;
    return found;
}

// ---- Polynomials with 30 digits ----

struct Coefficient {
    WideComplex value{};
    double error = 0;
};
using Polynomial = std::vector<Coefficient>;

Polynomial polynomial_of(const Exact& p) {
    const auto wide = [](const Rational& r) {
        return Wide{static_cast<double>(r.above)} / Wide{static_cast<double>(r.below)};
    };
    Polynomial result;
    for (const Gaussian& c : p) {
        const WideComplex value{wide(c.re), wide(c.im)};
        result.push_back({value, kLastDigits * size_of(value)});
    }
    return result;
}

// The larger part is about 2 to this power.
std::optional<int> exponent_of(const Coefficient& c) {
    const double size = std::max(std::fabs(c.value.re.high), std::fabs(c.value.im.high));
    return size > 0 ? std::optional(std::ilogb(size)) : std::nullopt;
}

// About how large the largest root is: 2 to this power. The terms with the numbers c and d of z^i
// and z^n are equally large at the (n - i)-th root of |c/d|.
int exponent_of_roots(const Polynomial& p) {
    const std::size_t n = p.size() - 1;
    std::optional<int> most;
    for (std::size_t i = 0; i < n; ++i) {
        const auto exponent = exponent_of(p[i]);
        if (!exponent) continue;
        const int ratio = (*exponent - *exponent_of(p[n])) / static_cast<int>(n - i);
        most = std::max(most.value_or(ratio), ratio);
    }
    return most.value_or(0);
}

// p for z / 2^k, times a power of 2 that makes its largest number about 1. No digit changes.
Polynomial in_units(const Polynomial& p, int k) {
    int most = std::numeric_limits<int>::min();
    for (std::size_t i = 0; i < p.size(); ++i) {
        const auto exponent = exponent_of(p[i]);
        if (exponent) most = std::max(most, *exponent + static_cast<int>(i) * k);
    }
    Polynomial scaled;
    for (std::size_t i = 0; i < p.size(); ++i) {
        const int shift = static_cast<int>(i) * k - most;
        const auto moved = [shift](const Wide& x) {
            return Wide{std::ldexp(x.high, shift), std::ldexp(x.low, shift)};
        };
        scaled.push_back(
            {{moved(p[i].value.re), moved(p[i].value.im)}, std::ldexp(p[i].error, shift)});
    }
    return scaled;
}

struct At {
    WideComplex value{};
    WideComplex slope{};
};
At at(const Polynomial& p, const WideComplex& z) {
    At result;
    for (std::size_t i = p.size(); i-- > 0;) {
        result.slope = result.slope * z + result.value;
        result.value = result.value * z + p[i].value;
    }
    return result;
}

// How far at(p, z).value can be from the exact value.
double error_at(const Polynomial& p, const WideComplex& z) {
    const double size = size_of(z);
    double error = 0;
    for (std::size_t i = p.size(); i-- > 0;) {
        error = error * size + p[i].error + 64 * kLastDigits * size_of(p[i].value);
    }
    return error;
}

// Where to begin to look for the roots: on circles around 0, as many on each as there are most
// likely roots of about this size (D. A. Bini, 1996). The sizes are the slopes of the line around
// the points (i, log|p_i|) from above.
std::vector<WideComplex> first_guesses(const Polynomial& p) {
    const std::size_t n = p.size() - 1;
    const auto height = [&p](std::size_t i) {
        const double size = size_of(p[i].value);
        return size > 0 ? std::log(size) : -1e300;
    };
    std::vector<std::size_t> corners{0};
    while (corners.back() < n) {
        const std::size_t from = corners.back();
        std::size_t best = from + 1;
        const auto slope = [&](std::size_t to) {
            return (height(to) - height(from)) / static_cast<double>(to - from);
        };
        for (std::size_t to = from + 2; to <= n; ++to) {
            if (slope(to) >= slope(best)) best = to;
        }
        corners.push_back(best);
    }
    std::vector<WideComplex> guesses;
    for (std::size_t c = 0; c + 1 < corners.size(); ++c) {
        const auto count = static_cast<double>(corners[c + 1] - corners[c]);
        const double radius = std::exp((height(corners[c]) - height(corners[c + 1])) / count);
        for (std::size_t k = corners[c]; k < corners[c + 1]; ++k) {
            // Not on both sides of the real numbers alike: such two would never part from another.
            const double angle = 2 * std::numbers::pi * static_cast<double>(k) / count + 0.7 +
                                 static_cast<double>(c);
            guesses.push_back({{radius * std::cos(angle)}, {radius * std::sin(angle)}});
        }
    }
    return guesses;
}

// All roots at once: each is improved as by Newton, but pushed away from where the others are
// (O. Aberth, 1973).
std::vector<WideComplex> improved(const Polynomial& p, std::vector<WideComplex> roots) {
    constexpr int kMostRounds = 300;
    std::vector<bool> found(roots.size(), false);
    for (int round = 0; round < kMostRounds && std::ranges::contains(found, false); ++round) {
        for (std::size_t i = 0; i < roots.size(); ++i) {
            if (found[i]) continue;
            const At here = at(p, roots[i]);
            const double value = size_of(here.value);
            if (value == 0) {
                found[i] = true;
                continue;
            }
            WideComplex others;
            for (std::size_t j = 0; j < roots.size(); ++j) {
                const WideComplex apart = roots[i] - roots[j];
                if (j != i && size_of(apart) > 0) others = others + WideComplex{{1}} / apart;
            }
            const WideComplex below = here.slope - here.value * others;
            if (size_of(below) == 0) continue;
            const WideComplex step = here.value / below;
            // One more step after the value is nothing but rounding
            found[i] =
                value <= error_at(p, roots[i]) || size_of(step) <= kLastDigits * size_of(roots[i]);
            roots[i] = roots[i] - step;
        }
    }
    return roots;
}

struct Root {
    WideComplex value{};
    double error = 0;  // how far it can be from the exact one
};

// How far each root can be from an exact one, if there is one for each. Around the root z_i, there
// is one no farther than n·|p(z_i)| / (|p_n| ∏ |z_i − z_j|), and only one if no two such circles
// touch (B. T. Smith, 1970).
std::optional<std::vector<Root>> with_errors(const Polynomial& p,
                                             const std::vector<WideComplex>& roots) {
    std::vector<Root> result;
    for (std::size_t i = 0; i < roots.size(); ++i) {
        double error = static_cast<double>(roots.size()) *
                       (size_of(at(p, roots[i]).value) + error_at(p, roots[i])) /
                       size_of(p.back().value);
        for (std::size_t j = 0; j < roots.size(); ++j) {
            if (j != i) error /= size_of(roots[i] - roots[j]);
        }
        if (!(error <= 1e-11 * size_of(roots[i]))) return std::nullopt;
        result.push_back({roots[i], error});
    }
    for (std::size_t i = 0; i < result.size(); ++i) {
        for (std::size_t j = 0; j < i; ++j) {
            const double apart = size_of(result[i].value - result[j].value);
            if (apart <= result[i].error + result[j].error) return std::nullopt;
        }
    }
    return result;
}

// Of a z^2 + b z + c: a root that is there twice is found also if the numbers are rounded.
std::optional<std::vector<Root>> quadratic_roots(const Polynomial& p) {
    const auto& [c, b, a] = std::array{p[0], p[1], p[2]};
    const WideComplex four_ac = WideComplex{{4}} * a.value * c.value;
    const WideComplex square = b.value * b.value;
    const WideComplex discriminant = square - four_ac;
    const double error = 2 * size_of(b.value) * b.error +
                         4 * (size_of(a.value) * c.error + size_of(c.value) * a.error) +
                         16 * kLastDigits * (size_of(square) + size_of(four_ac));
    const WideComplex two_a = WideComplex{{2}} * a.value;
    if (size_of(discriminant) <= 10 * error) {
        const WideComplex root = WideComplex{} - b.value / two_a;
        const double part = b.error / size_of(b.value) + a.error / size_of(a.value);
        return std::vector<Root>{{root, (part + 16 * kLastDigits) * size_of(root)}};
    }
    // The larger root first, so that its two terms do not cancel; the other one is c/a over it.
    WideComplex root = square_root(discriminant);
    const double same = b.value.re.high * root.re.high + b.value.im.high * root.im.high;
    if (same < 0) root = WideComplex{} - root;
    const WideComplex sum = WideComplex{} - (b.value + root);
    return with_errors(p, {sum / two_a, WideComplex{{2}} * c.value / sum});
}

}  // namespace

std::optional<std::vector<Complex>> complex_roots(std::vector<ComplexCoefficient> numbers) {
    Exact exact;
    Polynomial p;
    for (const ComplexCoefficient& c : numbers) {
        if (c.exact_re && c.exact_im) exact.push_back({*c.exact_re, *c.exact_im});
        p.push_back({{c.re, c.im}, c.error});
        if (!std::isfinite(size_of(p.back().value))) return std::nullopt;
    }
    if (exact.size() == p.size()) {
        if (const auto distinct = square_free(exact)) p = polynomial_of(*distinct);
    }
    std::vector<Complex> found;
    const auto is_zero = [](const Coefficient& c) { return size_of(c.value) <= 10 * c.error; };
    if (is_zero(p.front())) found.push_back({});
    p.erase(p.begin(), std::ranges::find_if_not(p, is_zero));
    if (p.size() < 2) return found;

    const int k = exponent_of_roots(p);
    p = in_units(p, k);
    std::optional<std::vector<Root>> roots;
    if (p.size() == 2) {
        roots = with_errors(p, {WideComplex{} - p[0].value / p[1].value});
    } else if (p.size() == 3) {
        roots = quadratic_roots(p);
    } else {
        roots = with_errors(p, improved(p, first_guesses(p)));
    }
    if (!roots) return std::nullopt;
    for (const auto& [value, error] : *roots) {
        const auto part = [&error, k](const Wide& x) {
            return std::fabs(x.high) <= error ? 0 : std::ldexp(x.high, k);
        };
        const Complex root{part(value.re), part(value.im)};
        if (!std::isfinite(root.re) || !std::isfinite(root.im)) return std::nullopt;
        found.push_back(root);
    }
    return found;
}

}  // namespace calc::sheet
