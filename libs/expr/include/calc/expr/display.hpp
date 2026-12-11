#pragma once

#include <optional>
#include <string>

namespace calc::expr {

// How results are written: the NORMAL / SCI / ENG row of the TI-84 MODE screen.
enum class Notation {
    Normal,       // 12345.678, with scientific notation only for very large or small numbers
    Scientific,   // 1.2345678e4: one digit before the point
    Engineering,  // 12.345678e3: an exponent that is a multiple of 3, 1 to 3 digits before it
};

inline constexpr int kMaxFix = 9;  // FIX 0 to FIX 9

// The display mode (docs/01-requirements.md, section 3.1): the notation, and FLOAT or FIX n,
// the FLOAT 0123456789 row of the TI-84 MODE screen. It changes how a number is shown, never
// the number itself. DisplayMode{} is NORMAL FLOAT, the default.
struct DisplayMode {
    Notation notation = Notation::Normal;
    // FIX n: n digits after the point, 0 to kMaxFix. Empty: FLOAT, as many as the number needs.
    std::optional<int> fix{};

    bool operator==(const DisplayMode&) const = default;
};

// Text for the user, in the display mode `mode`:
// - At most 10 significant digits. FIX n shows n digits after the point, or fewer when the
//   number has so many digits before the point that n more would make more than 10.
// - The digits are those of the shortest decimal that reads back as exactly `value`, the text
//   that format_exact (number.hpp) writes, rounded half away from zero to the digits shown.
//   So 2.5 in FIX 0 is 3, and 1.005 in FIX 2 is 1.01 (choice A1 of step 10).
// - NORMAL writes the number the usual way, 12345.678, unless its absolute value, rounded to
//   10 significant digits, is below 0.0001 or at least 1e10: then it uses scientific notation.
// - An exponent is written after 'e', without '+' or leading zeros: 1.5e20, 1e-5.
// - 0 is "0" in every notation ("0.00" in FIX 2), and a number that rounds to 0, such as
//   -0.001 in FIX 2, has no minus sign (rule N6: -0 is shown as 0).
std::string format_for_display(double value, DisplayMode mode = {});

}  // namespace calc::expr
