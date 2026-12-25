#pragma once

#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "calc/expr/trig.hpp"
#include "calc/sheet/expression.hpp"
#include "calc/sheet/reader.hpp"
#include "calc/sheet/sheet.hpp"

namespace calc::sheet {

// Angles in the lines of a sheet, for the hints that one was most likely meant in degrees, or in
// radians (docs/07-mac-app.md, section 3, step 21).

// An angle as it is written in a line: what sin, cos or tan is taken of, as the 30 of sin(30), or
// an end of a range, as the 360 of 0 ≤ x ≤ 360.
struct WrittenAngle {
    std::vector<Token> tokens{};  // at least one, and no End
    bool bare = false;            // sin 2a, without parentheses

    // Whether it is only a number or a name, which can have a - in front.
    bool is_one_token() const;
};

// What sin, cos and tan are taken of in `tokens`, which end with End.
std::vector<WrittenAngle> angles_in(std::span<const Token> tokens, const Names& names,
                                    std::string_view parameter);

// Whether the tokens, which end with End, have anything to do with angles: sin, asin and so on, or
// a °. They need not be a complete expression.
bool uses_angles(std::span<const Token> tokens, const Names& names, std::string_view parameter);

// An angle that was most likely meant in the other unit.
struct OddAngle {
    WrittenAngle written{};
    std::optional<double> value{};  // nothing if it changes with x
};

// What to say about them, at least one, which are from the line `text`.
AngleHint hint_about(std::span<const OddAngle> angles, std::string_view text,
                     expr::AngleMode angle_mode);

// Whether it is asin, acos or atan.
bool gives_angle(const expr::BuiltinInfo& function);

// Whether the expression has a number in radians in it: π, or the result of asin, acos or atan. A
// 30° has, too, where angles are in radians.
bool has_radians(const Expression& expression);

// Whether the expression has a π that is not below a fraction line, as pi/6 and 2pi x have it, but
// not 180/pi, which makes degrees of an angle in radians.
bool has_pi_above(const Expression& expression);

// Whether a curve, whose names and functions are filled in (evaluator.hpp), has sin, cos or tan of
// something that changes with x.
bool is_wave(const Expression& prepared);

}  // namespace calc::sheet
