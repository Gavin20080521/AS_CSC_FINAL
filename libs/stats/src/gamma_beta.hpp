#pragma once

#include "calc/stats/distribution.hpp"

namespace calc::stats {

// m^x e^-m / Γ(x + 1), for x ≥ 0: if x is a whole number, the probability of x events where m are
// expected.
double poisson_term(double x, double m);

// Γ(k + r + 1)/(Γ(k + 1) Γ(r + 1)) p^k q^r, with q = 1 - p: if k and r are whole numbers, the
// probability that k tries succeed and the rest, r tries, fail.
double binomial_term(double k, double rest, double p, double q);

// The height of the curve of t with ν degrees of freedom: (1 + t²/ν)^(-(ν + 1)/2) times
// Γ((ν + 1)/2)/(Γ(ν/2) √(πν)).
double student_term(double t, double freedom);

// The incomplete gamma function as a part of the whole one, P(a, x), and the other part, Q(a, x).
Parts gamma_parts(double a, double x);

// The same for the beta function: I_x(a, b) and 1 - I_x(a, b), with y = 1 - x.
Parts beta_parts(double a, double b, double x, double y);

}  // namespace calc::stats
