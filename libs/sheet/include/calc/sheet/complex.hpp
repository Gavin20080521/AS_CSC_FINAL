#pragma once

#include <string_view>

namespace calc::sheet {

// The number re + im·i (docs/07-mac-app.md, section 3, step 23).
struct Complex {
    double re = 0;
    double im = 0;

    bool is_real() const { return im == 0; }
    bool operator==(const Complex&) const = default;
};

// As it is typed, unless a line or a column has this name.
inline constexpr std::string_view kImaginaryUnit = "i";

}  // namespace calc::sheet
