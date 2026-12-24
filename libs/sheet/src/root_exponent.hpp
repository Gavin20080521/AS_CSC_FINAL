#pragma once

// An exponent that is written as a fraction of whole numbers means a root: (-8)^(1/3) is -2, and
// 8^(2/3) is exactly 4. The terminal program only looks at the value of the exponent (rule N7),
// where 1/3 is a decimal like any other. Only for the code of calc_sheet.

#include <cmath>
#include <numeric>
#include <optional>

#include "calc/sheet/expression.hpp"

namespace calc::sheet {

// above/below in lowest terms, with below at least 1.
struct RootExponent {
    double above;
    double below;
};

inline std::optional<RootExponent> root_exponent(double above, double below) {
    const auto fits = [](double number) {
        return std::trunc(number) == number && number != 0 && std::fabs(number) <= 1000;
    };
    if (!fits(above) || !fits(below)) return std::nullopt;
    const int divisor = std::gcd(static_cast<int>(above), static_cast<int>(below));
    const double sign = below < 0 ? -1 : 1;
    return RootExponent{sign * above / divisor, sign * below / divisor};
}

// The a/b of an exponent written as a/b or -a/b; or nullptr.
inline const Expression* written_quotient(const Expression& exponent) {
    const Expression& e = exponent.kind == Kind::Negate ? *exponent.parts[0] : exponent;
    return e.kind == Kind::Divide ? &e : nullptr;
}

}  // namespace calc::sheet
