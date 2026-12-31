// Tests for complex numbers (step 23): their arithmetic and what is nothing but rounding in it.

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <complex>
#include <cstddef>
#include <cstdint>
#include <format>
#include <limits>
#include <numbers>
#include <optional>
#include <random>
#include <string>
#include <vector>

#include "calc/expr/trig.hpp"
#include "complex_math.hpp"
#include "complex_roots.hpp"
#include "seed.hpp"

using calc::expr::AngleMode;
using calc::sheet::Complex;
using calc::sheet::rounded;
using calc::sheet::RoundedComplex;

namespace {

constexpr double kPi = std::numbers::pi;
constexpr RoundedComplex kI{{0, 1}};

RoundedComplex number(double re, double im) { return rounded(Complex{re, im}); }

double distance(const Complex& found, const std::complex<double>& right) {
    return std::hypot(found.re - right.real(), found.im - right.imag());
}
// Whether the two are the same but for the last digits of the larger part.
bool is_near(const Complex& found, const std::complex<double>& right, double digits = 1e-14) {
    return distance(found, right) <=
           digits * std::max(std::abs(right), std::numeric_limits<double>::min());
}
// Some functions of the standard library lose digits, most of all where they are next to 0.
bool is_about(const Complex& found, const std::complex<double>& right) {
    return distance(found, right) <= 1e-13 * std::max(std::abs(right), 1.0);
}

bool is_minus_0(double x) { return x == 0 && std::signbit(x); }

}  // namespace

TEST_CASE("Complex numbers: whole ones are calculated exactly") {
    const RoundedComplex z = number(2, 3);
    const RoundedComplex w = number(1, -1);
    CHECK((z * w).value == Complex{5, 1});
    CHECK((z + w).value == Complex{3, 2});
    CHECK((z - w).value == Complex{1, 4});
    CHECK((z / w).value == Complex{-0.5, 2.5});
    CHECK((kI * kI).value == Complex{-1, 0});
    CHECK((RoundedComplex{{1, 0}} / kI).value == Complex{0, -1});
    CHECK(whole_power(number(1, 1), 8).value == Complex{16, 0});
    CHECK(whole_power(number(1, 1), 7).value == Complex{8, -8});
    CHECK(whole_power(number(2, 1), -1).value == Complex{0.4, -0.2});
    CHECK(whole_power(kI, 1e9).value == Complex{1, 0});
    CHECK(whole_power(kI, -999'999'999).value == Complex{0, 1});
    CHECK(whole_power(number(0, 0), 0).value == Complex{1, 0});
    CHECK((number(1e15, 1) * number(1, 1)).value == Complex{1e15 - 1, 1e15 + 1});
    CHECK((number(1e15, 1) - number(1e15, 0)).value == Complex{0, 1});
    // The products are much larger than what they differ by.
    CHECK((number(94906267, 94906266) * number(94906265, 94906266)).value.re == -1);
}

TEST_CASE("Complex numbers: the square root") {
    CHECK(square_root(number(-4, 0)).value == Complex{0, 2});
    CHECK(square_root(number(-2, 0)).value == Complex{0, std::sqrt(2.0)});
    CHECK(square_root(number(3, 4)).value == Complex{2, 1});
    CHECK(square_root(number(3, -4)).value == Complex{2, -1});
    CHECK(square_root(number(-3, 4)).value == Complex{1, 2});
    CHECK(square_root(number(-3, -4)).value == Complex{1, -2});
    CHECK(square_root(number(0, 2)).value == Complex{1, 1});
    CHECK(square_root(number(0, -2)).value == Complex{1, -1});
    CHECK(square_root(number(0, 0)).value == Complex{});
    CHECK(square_root(number(2, 0)).value == Complex{std::sqrt(2.0), 0});
    CHECK(square_root(number(-1e300, 0)).value == Complex{0, 1e150});
    CHECK(square_root(number(-0x1p-1040, 0)).value == Complex{0, 0x1p-520});
    CHECK(is_near(square_root(number(-1, 1e-20)).value, {5e-21, 1}));
    CHECK(square_root(number(-1, 1e-20)).value.re == 5e-21);
    // Neither part of a huge number overflows on the way.
    CHECK(is_near(square_root(number(1.5e308, 1.5e308)).value,
                  2.0 * std::sqrt(std::complex<double>{1.5e308 / 4, 1.5e308 / 4})));
}

TEST_CASE("Complex numbers: what is only rounding is 0") {
    const double root3 = std::sqrt(3.0);
    CHECK(whole_power(number(-1, root3), 3).is_real());
    CHECK(std::fabs(whole_power(number(-1, root3), 3).value.re - 8) < 1e-14);
    CHECK(whole_power(number(0.5, root3 / 2), 6).is_real());
    CHECK(exponential(number(0, kPi)).value == Complex{-1, 0});
    CHECK(exponential(number(0, kPi / 2)).value == Complex{0, 1});
    CHECK((exponential(number(0, kPi / 3)) * exponential(number(0, 2 * kPi / 3))).is_real());
    CHECK((number(0.1, 0) + number(0.2, 0) - number(0.3, 0)).value == Complex{});
    CHECK((number(0.1, 0.7) * number(0.1, -0.7)).is_real());
    const RoundedComplex w = root(number(0, 8), 3);  // √3 + i
    CHECK(is_near(w.value, {root3, 1}));
    CHECK(whole_power(w, 3).value.re == 0);
    CHECK(whole_power(w, 6).is_real());
    CHECK((sine(kI, AngleMode::Radians) * kI).is_real());
    CHECK((cosine(number(1, 2), AngleMode::Radians) - cosine(number(-1, -2), AngleMode::Radians))
              .value == Complex{});

    // But not what is known, however small it is.
    CHECK((number(1, 0) + number(0, 1e-16)).value == Complex{1, 1e-16});
    CHECK((number(0.1, 1e-17) * number(0.1, 1e-17)).value.im > 1.9e-18);
    CHECK(exponential(number(0.1, 1e-17)).value.im > 1e-17);
    CHECK((number(1e15, 1) * number(0.1, 0)).value.im == 0.1);
    CHECK(logarithm(number(3.3, 1e-18)).value.im > 3e-19);
    CHECK(square_root(number(3.3, 1e-18)).value.im > 2e-19);
}

TEST_CASE("Complex numbers: |z| and the angle") {
    CHECK(modulus(number(3, 4)).value == Complex{5, 0});
    CHECK(modulus(number(0, 0)).value == Complex{});
    CHECK(modulus(number(-7, 0)).value == Complex{7, 0});
    CHECK(argument(number(1, 0), AngleMode::Radians).value == Complex{0, 0});
    CHECK(argument(number(-1, 0), AngleMode::Radians).value == Complex{kPi, 0});
    CHECK(argument(number(0, -2), AngleMode::Radians).value == Complex{-kPi / 2, 0});
    CHECK(argument(number(1, 1), AngleMode::Radians).value == Complex{kPi / 4, 0});
    struct Known {
        double re;
        double im;
        double degrees;
    };
    for (const Known& known :
         {Known{5, 0, 0}, Known{2, 2, 45}, Known{0, 3, 90}, Known{-1, 1, 135}, Known{-4, 0, 180},
          Known{-1, -1, -135}, Known{0, -3, -90}, Known{7, -7, -45}}) {
        INFO(known.degrees);
        CHECK(argument(number(known.re, known.im), AngleMode::Degrees).value ==
              Complex{known.degrees, 0});
    }
    CHECK(std::fabs(argument(number(1, 2), AngleMode::Degrees).value.re - 63.43494882292201) <
          1e-13);
    CHECK(std::fabs(argument(number(-2, 1), AngleMode::Degrees).value.re - 153.434948822922) <
          1e-12);
    CHECK(conjugate(number(3, 4)).value == Complex{3, -4});
    CHECK_FALSE(is_minus_0(conjugate(number(3, 0)).value.im));
    CHECK_FALSE(is_minus_0((-number(0, 1)).value.re));
}

TEST_CASE("Complex numbers: functions give what the standard library gives") {
    std::mt19937 random(test_seed(2323));
    std::normal_distribution<double> part(0, 2);
    std::uniform_int_distribution<int> power(-12, 12);
    std::uniform_int_distribution<int> degree(3, 9);
    for (int i = 0; i < 20000; ++i) {
        const std::complex<double> z{part(random), part(random)};
        const std::complex<double> w{part(random), part(random)};
        const RoundedComplex a = number(z.real(), z.imag());
        const RoundedComplex b = number(w.real(), w.imag());
        INFO("z = " << z << ", w = " << w);
        const auto r = AngleMode::Radians;
        CHECK(is_near((a * b).value, z * w));
        CHECK(is_near((a / b).value, z / w));
        CHECK(is_near(exponential(a).value, std::exp(z)));
        CHECK(is_about(logarithm(a).value, std::log(z)));
        CHECK(is_near(square_root(a).value, std::sqrt(z)));
        CHECK(is_near(sine(a, r).value, std::sin(z)));
        CHECK(is_near(cosine(a, r).value, std::cos(z)));
        CHECK(is_near(tangent(a, r).value, std::sin(z) / std::cos(z)));
        CHECK(is_about(arcsine(a, r).value, std::asin(z)));
        CHECK(is_about(arccosine(a, r).value, std::acos(z)));
        CHECK(is_about(arctangent(a, r).value, std::atan(z)));
        const int n = power(random);
        CHECK(is_near(whole_power(a, n).value, std::pow(z, n), 1e-13));
        const double m = degree(random);
        CHECK(is_near(root(a, m).value, std::pow(z, 1 / m)));
        CHECK(is_near(whole_power(root(a, m), m).value, z, 1e-13));
        // In degrees, the angle is only another number.
        const RoundedComplex in_degrees = number(z.real() * 180 / kPi, z.imag() * 180 / kPi);
        CHECK(is_about(sine(in_degrees, AngleMode::Degrees).value, std::sin(z)));
        CHECK(is_about(cosine(in_degrees, AngleMode::Degrees).value, std::cos(z)));
        CHECK(is_about(arctangent(a, AngleMode::Degrees).value, std::atan(z) * (180 / kPi)));
    }
    CHECK(is_near(tangent(number(1, 30), AngleMode::Radians).value, {1.5924545408982664e-26, 1}));
    CHECK(is_near(arctangent(number(1e-9, -1), AngleMode::Radians).value,
                  {0.7853981636474483, -10.708206508753179}));
    CHECK(tangent(number(1, 800), AngleMode::Radians).value == Complex{0, 1});
}

TEST_CASE("Complex numbers: the error is never smaller than it is") {
    // z^n·z^-n, √z² and so on are known: what is left after subtracting that has to be 0 within the
    // error that was calculated on the way.
    std::mt19937 random(test_seed(77));
    std::normal_distribution<double> part(0, 3);
    std::uniform_int_distribution<int> power(2, 30);
    const auto r = AngleMode::Radians;
    int far_too_large = 0;
    for (int i = 0; i < 20000; ++i) {
        const RoundedComplex a = number(part(random), part(random));
        const RoundedComplex b = number(part(random), part(random));
        const RoundedComplex one = number(1, 0);
        const double n = power(random);
        INFO("a = " << a.value.re << " + " << a.value.im << "i, b = " << b.value.re << " + "
                    << b.value.im << "i, n = " << n);
        const auto is_zero = [&far_too_large](const RoundedComplex& z, double size = 1) {
            if (std::hypot(z.error.re, z.error.im) > 1e-11 * std::max(size, 1.0)) ++far_too_large;
            return z.is_zero();
        };
        CHECK(is_zero(whole_power(a, n) / whole_power(a, n - 1) - a));
        CHECK(is_zero(whole_power(square_root(a), 2) - a));
        CHECK(is_zero(whole_power(root(a, 5), 5) - a));
        CHECK(is_zero(exponential(logarithm(a)) - a));
        CHECK(is_zero(exponential(a) * exponential(-a) - one));
        CHECK(is_zero(a / b * b - a));
        CHECK(is_zero((a + b) * (a - b) - (a * a - b * b), 100));
        const double large = std::exp(2 * std::fabs(a.value.im));
        CHECK(is_zero(whole_power(sine(a, r), 2) + whole_power(cosine(a, r), 2) - one, large));
        CHECK(is_zero(sine(arcsine(a, r), r) - a));
        CHECK(is_zero(cosine(arccosine(a, r), r) - a));
        CHECK(is_zero(tangent(arctangent(a, r), r) - a, 100));
        CHECK(is_zero(modulus(a) * exponential(kI * argument(a, r)) - a));
        CHECK(is_zero(modulus(a) * modulus(a) - a * conjugate(a), 100));
    }
    CHECK(far_too_large < 200);
}

namespace {

using calc::sheet::complex_roots;
using calc::sheet::ComplexCoefficient;
using calc::sheet::rational::Rational;
using Number = std::complex<double>;

ComplexCoefficient exact_number(std::int64_t re, std::int64_t im) {
    return {.re = {static_cast<double>(re)},
            .im = {static_cast<double>(im)},
            .exact_re = Rational{re},
            .exact_im = Rational{im}};
}
ComplexCoefficient rounded_number(const Number& z) {
    return {.re = {z.real()}, .im = {z.imag()}, .error = 0x1p-53 * std::abs(z)};
}

// Whether `found` are these numbers, each once and in any order.
bool are(const std::optional<std::vector<Complex>>& found, const std::vector<Number>& right,
         double digits = 1e-13) {
    if (!found || found->size() != right.size()) return false;
    return std::ranges::all_of(right, [&](const Number& z) {
        return std::ranges::count_if(
                   *found, [&](const Complex& root) { return is_near(root, z, digits); }) == 1;
    });
}

}  // namespace

TEST_CASE("Complex roots: of simple polynomials") {
    const auto of = [](const std::vector<Number>& numbers) {
        std::vector<ComplexCoefficient> p;
        for (const Number& z : numbers) {
            p.push_back(exact_number(static_cast<std::int64_t>(z.real()),
                                     static_cast<std::int64_t>(z.imag())));
        }
        return complex_roots(p);
    };
    CHECK(are(of({5, 2, 1}), {{-1, 2}, {-1, -2}}));
    CHECK(are(of({{0, -8}, 0, 0, 1}), {{std::sqrt(3), 1}, {-std::sqrt(3), 1}, {0, -2}}));
    CHECK(are(of({{-3, -4}, 0, 1}), {{2, 1}, {-2, -1}}));
    CHECK(are(of({0, 0, 4, 0, 1}), {{0, 0}, {0, 2}, {0, -2}}));
    CHECK(are(of({0, 0, 0, {1, 1}}), {{0, 0}}));
    CHECK(are(of({{2, 4}, {1, 1}}), {{-3, -1}}));
    // A part that is 0 is really 0, so that a real root is real.
    const auto cubic = of({-8, 0, 0, 1});
    REQUIRE(cubic);
    CHECK(std::ranges::count_if(*cubic, &Complex::is_real) == 1);
    const auto quartic = of({4, 0, 5, 0, 1});
    REQUIRE(quartic);
    CHECK(std::ranges::all_of(*quartic, [](const Complex& z) { return z.re == 0; }));
    // (z^2 + 1)^15 has only two.
    std::vector<ComplexCoefficient> high(31, exact_number(0, 0));
    std::int64_t choices = 1;
    for (std::int64_t k = 0; k <= 15; ++k) {
        high[static_cast<std::size_t>(2 * k)] = exact_number(choices, 0);
        choices = choices * (15 - k) / (k + 1);
    }
    CHECK(are(complex_roots(high), {{0, 1}, {0, -1}}));
    // Very large and very small ones
    CHECK(are(complex_roots({rounded_number({0, -1e300}), rounded_number(0), rounded_number(1)}),
              {std::sqrt(Number(0, 1e300)), -std::sqrt(Number(0, 1e300))}));
    CHECK(are(complex_roots({rounded_number(1), rounded_number(0), rounded_number(1e20)}),
              {{0, 1e-10}, {0, -1e-10}}));
}

TEST_CASE("Complex roots: of random products, where a root can be there more than once") {
    std::mt19937 random(test_seed(78));
    std::uniform_int_distribution<int> part(-6, 6);
    std::uniform_int_distribution<int> count(1, 4);
    std::uniform_int_distribution<int> times(1, 3);
    for (int i = 0; i < 1000; ++i) {
        std::vector<Number> roots;
        std::vector<Number> p{1};  // all whole numbers below 2^53
        std::string text;
        const int factors = count(random);
        for (int k = 0; k < factors; ++k) {
            const Number root(part(random), part(random));
            if (!std::ranges::contains(roots, root)) roots.push_back(root);
            for (int n = times(random); n > 0; --n) {
                p.insert(p.begin(), 0);  // times z, and minus the root times p
                for (std::size_t j = 0; j + 1 < p.size(); ++j) p[j] -= root * p[j + 1];
                text += std::format("(z - ({} + {}i))", root.real(), root.imag());
            }
        }
        CAPTURE(text);
        std::vector<ComplexCoefficient> numbers;
        for (const Number& z : p) {
            numbers.push_back(exact_number(static_cast<std::int64_t>(z.real()),
                                           static_cast<std::int64_t>(z.imag())));
        }
        CHECK(are(complex_roots(numbers), roots, 1e-12));
    }
}

TEST_CASE("Complex roots: of random numbers") {
    std::mt19937 random(test_seed(79));
    std::normal_distribution<double> part(0, 3);
    std::uniform_int_distribution<int> degree(1, 30);
    for (int i = 0; i < 500; ++i) {
        std::vector<Number> p;
        std::vector<ComplexCoefficient> numbers;
        for (int k = degree(random); k >= 0; --k) {
            p.emplace_back(part(random), i % 2 == 0 ? 0 : part(random));
            numbers.push_back(rounded_number(p.back()));
        }
        const auto roots = complex_roots(numbers);
        REQUIRE(roots);
        CHECK(roots->size() == p.size() - 1);
        for (const Complex& root : *roots) {
            const Number z(root.re, root.im);
            Number value = 0;
            double size = 0;
            for (std::size_t k = p.size(); k-- > 0;) {
                value = value * z + p[k];
                size = size * std::abs(z) + std::abs(p[k]);
            }
            CHECK(std::abs(value) <= 1e-13 * size);
            // With real numbers, the root with the other sign before its i is there too.
            if (i % 2 == 0) {
                CHECK(std::ranges::any_of(*roots, [&z](const Complex& other) {
                    return is_near(other, std::conj(z), 1e-10);
                }));
            }
        }
    }
}
