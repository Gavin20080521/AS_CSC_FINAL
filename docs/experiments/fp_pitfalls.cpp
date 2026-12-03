// Floating-point pitfalls a calculator engine must handle deliberately.
// Results are recorded in docs/01-requirements.md, section 3.2
// (Apple clang 17.0.0, libc++ 20.1, macOS 27.0 arm64, 2026-12-03).
//
// Build and run from the repository root:
//   mkdir -p build && clang++ -std=c++23 -O2 docs/experiments/fp_pitfalls.cpp -o build/fp_pitfalls && ./build/fp_pitfalls
// Then build again with -ffast-math and compare line [9]:
//   clang++ -std=c++23 -O2 -ffast-math docs/experiments/fp_pitfalls.cpp -o build/fp_fast && ./build/fp_fast
#include <cmath>
#include <complex>
#include <cstdio>
#include <numbers>
#include <vector>

int main(int argc, char**) {
    using std::numbers::pi;
    std::printf("[1] 0.1 + 0.2           = %.17g   (10 sig digits: %.10g)\n", 0.1 + 0.2, 0.1 + 0.2);
    std::printf("[2] floor(0.29 * 100)   = %.17g   (0.29*100 = %.17g)\n", std::floor(0.29 * 100), 0.29 * 100);
    std::printf("[3] sin(pi)             = %.17g\n", std::sin(pi));

    // [4] Degree mode: naive conversion vs. exact reduction in degrees first.
    double naive = std::sin(180.0 * pi / 180.0);
    double r = std::fmod(180.0, 360.0);  // fmod is exact for doubles
    double exact = (r == 0.0 || r == 180.0) ? 0.0 : std::sin(r * pi / 180.0);
    std::printf("[4] sin(180 deg) naive  = %.17g   exact-reduction = %.17g\n", naive, exact);

    // [5] std::pow on complex numbers goes through exp(y*log(x)).
    std::complex<double> i(0.0, 1.0);
    auto p = std::pow(i, 2);
    auto m = i * i;
    std::printf("[5] std::pow(i, 2)      = (%.17g, %.17g)\n", p.real(), p.imag());
    std::printf("    i * i               = (%.17g, %.17g)\n", m.real(), m.imag());

    // [6] Variance: textbook one-pass formula vs. Welford's algorithm.
    std::vector<double> xs = {1e9 + 1, 1e9 + 2, 1e9 + 3};  // true sample variance = 1
    double s = 0, s2 = 0;
    for (double x : xs) { s += x; s2 += x * x; }
    double n = static_cast<double>(xs.size());
    double var_naive = (s2 - s * s / n) / (n - 1);
    double mean = 0, m2 = 0;
    int k = 0;
    for (double x : xs) { ++k; double d = x - mean; mean += d / k; m2 += d * (x - mean); }
    std::printf("[6] variance naive      = %.17g   Welford = %.17g   (true 1)\n", var_naive, m2 / (k - 1));

    // [7] Normal CDF lower tail: 0.5*(1+erf) cancels catastrophically, erfc does not.
    double z = -10;
    std::printf("[7] Phi(-10) via erf    = %.17g   via erfc = %.17g   (true ~7.6198530241605e-24)\n",
                0.5 * (1 + std::erf(z / std::sqrt(2.0))), 0.5 * std::erfc(-z / std::sqrt(2.0)));

    // [8] Finite-difference derivative of sin at x = 1: error vs. step h (true value cos 1).
    std::printf("[8] h        forward-diff error    central-diff error\n");
    for (double h : {1e-2, 1e-4, 1e-6, 1e-8, 1e-10, 1e-12}) {
        double fwd = (std::sin(1 + h) - std::sin(1)) / h;
        double cen = (std::sin(1 + h) - std::sin(1 - h)) / (2 * h);
        std::printf("    %-8g %-21.3e %.3e\n", h, std::fabs(fwd - std::cos(1.0)), std::fabs(cen - std::cos(1.0)));
    }

    // [9] NaN detection. `zero` is 0 at run time but unknown to the optimizer.
    double zero = static_cast<double>(argc - 1);
    double hole = zero / zero;  // e.g. 0/0 at a hole in a graph
    std::printf("[9] isnan(0.0/0.0)      = %d   (expected 1)\n", std::isnan(hole) ? 1 : 0);
}
