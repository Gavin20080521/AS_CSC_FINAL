// Rough measurement, NOT the project's design: how fast is the most naive
// tree-walking interpreter compared with native C++, and is it fast enough for graphing?
// It measures single evaluations of two simple expressions. The per-redraw figure it prints
// is an extrapolation from those numbers, not a measured frame.
// Results are recorded in docs/01-requirements.md, section 4.
//
// Build and run from the repository root:
//   mkdir -p build && clang++ -std=c++23 -O2 docs/experiments/eval_bench.cpp -o build/eval_bench && ./build/eval_bench
#include <chrono>
#include <cmath>
#include <cstdio>
#include <memory>

enum class K { Num, X, Add, Sub, Mul, Pow, Sin, Cos };
struct Node {
    K k;
    double v = 0;
    std::unique_ptr<Node> a, b;
};
using P = std::unique_ptr<Node>;

P num(double v) { auto n = std::make_unique<Node>(); n->k = K::Num; n->v = v; return n; }
P var() { auto n = std::make_unique<Node>(); n->k = K::X; return n; }
P bin(K k, P a, P b) { auto n = std::make_unique<Node>(); n->k = k; n->a = std::move(a); n->b = std::move(b); return n; }
P un(K k, P a) { auto n = std::make_unique<Node>(); n->k = k; n->a = std::move(a); return n; }

double eval(const Node& n, double x) {
    switch (n.k) {
        case K::Num: return n.v;
        case K::X:   return x;
        case K::Add: return eval(*n.a, x) + eval(*n.b, x);
        case K::Sub: return eval(*n.a, x) - eval(*n.b, x);
        case K::Mul: return eval(*n.a, x) * eval(*n.b, x);
        case K::Pow: return std::pow(eval(*n.a, x), eval(*n.b, x));
        case K::Sin: return std::sin(eval(*n.a, x));
        case K::Cos: return std::cos(eval(*n.a, x));
    }
    return NAN;
}

template <class F>
double bench(const char* name, F f, int n) {
    volatile double sink = 0;
    auto t0 = std::chrono::steady_clock::now();
    for (int i = 0; i < n; ++i) sink = sink + f(-10.0 + 20.0 * i / n);
    auto t1 = std::chrono::steady_clock::now();
    double ns = std::chrono::duration<double, std::nano>(t1 - t0).count() / n;
    std::printf("%-36s %7.1f ns/eval\n", name, ns);
    return ns;
}

int main() {
    P e1 = bin(K::Add, bin(K::Pow, un(K::Sin, var()), num(2)), bin(K::Pow, un(K::Cos, var()), num(2)));  // sin(x)^2+cos(x)^2
    P e2 = bin(K::Add, bin(K::Sub, bin(K::Mul, num(3), bin(K::Pow, var(), num(3))), bin(K::Mul, num(2), var())), num(1));  // 3x^3-2x+1
    const int N = 5'000'000;
    double t1 = bench("tree-walk  sin(x)^2+cos(x)^2", [&](double x) { return eval(*e1, x); }, N);
    bench("native C++ sin(x)^2+cos(x)^2", [](double x) { return std::pow(std::sin(x), 2) + std::pow(std::cos(x), 2); }, N);
    double t2 = bench("tree-walk  3x^3-2x+1", [&](double x) { return eval(*e2, x); }, N);
    bench("native C++ 3x^3-2x+1", [](double x) { return 3 * std::pow(x, 3) - 2 * x + 1; }, N);
    // Extrapolation: the slower per-evaluation time above times 10 functions x 2000 samples.
    // Sampling logic, drawing and display are not included, so a whole frame is NOT measured.
    double frame_ms = 10 * 2000 * (t1 > t2 ? t1 : t2) / 1e6;
    std::printf("=> extrapolated evaluation time for 10 functions x 2000 samples ~ %.2f ms\n"
                "   (whole frame not measured; 60 fps budget: 16.7 ms)\n", frame_ms);
}
