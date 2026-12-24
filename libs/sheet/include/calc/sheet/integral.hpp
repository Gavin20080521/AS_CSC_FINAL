#pragma once

#include <cstddef>
#include <expected>
#include <string>
#include <string_view>

#include "calc/expr/trig.hpp"
#include "calc/sheet/evaluator.hpp"

namespace calc::sheet {

// A definite integral, such as ∫(x^2, 0, 1) (docs/07-mac-app.md, section 3, step 20).
struct IntegralValue {
    double value = 0;    // from `from` to `to`: negative if `to` is the smaller one
    double area = 0;     // between the curve and the x axis, all of it counted positive; NaN if the
                         // curve crosses the axis too often to tell
    bool below = false;  // part of that area is below the x axis
};

// How often one integral may calculate the curve, at most: about 0.1 s for a short expression.
inline constexpr std::size_t kMostIntegrandValues = 1'000'000;

// The integral of `f`, an expression whose parameter is x, from `from` to `to`; or why there is
// none, as a message for the user. The 10 digits that the sheet shows are right. Where the positive
// and the negative parts are almost equal, fewer are known, and the value has only these:
// ∫(sin(x), 0, 6.28) is 5.07308662·10^-6.
//
// It is a tanh-sinh (double exponential) quadrature, which is exact to the last digits for smooth
// curves after a few hundred values, and also near an end where the curve goes to infinity, as
// 1/√x does at 0. First the curve is looked at in 1000 places: it is cut where it jumps or has a
// pole (tan(x) at π/2), where it has no value at a single x (sin(x)/x at 0), at its zeros and at
// its highest and lowest points. The 1000 places do not show a spike between two of them, so it is
// cut too where the formula says that there can be one (places.hpp). A piece whose integral does
// not settle is cut in half again and again, until that does not help. A pole where the curve grows
// like 1/x or faster makes the integral infinite.
//
// Most values are calculated very close to the places where the curve is cut, with all their
// digits (near.hpp).
//
// `variable` is the name of x, for the messages: "t" in ∫(4.9t^2, 0, 2). If f would have to be
// calculated more than `most_values` times, the integral cannot be calculated accurately.
std::expected<IntegralValue, std::string> integrate(const Prepared& f, expr::AngleMode angle_mode,
                                                    double from, double to,
                                                    std::string_view variable = "x",
                                                    std::size_t most_values = kMostIntegrandValues);

}  // namespace calc::sheet
