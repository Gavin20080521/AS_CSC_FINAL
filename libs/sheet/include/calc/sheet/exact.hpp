#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "calc/sheet/complex.hpp"
#include "calc/sheet/formula.hpp"

namespace calc::sheet {

// A number as a textbook writes it exactly (docs/07-mac-app.md, section 3, step 20):
//   Fraction:  whole / below                     3, −9/4
//   Root:      whole / below · √root             3√2, √3/2
//   Pi:        whole / below · π                 π/6, 2π
//   RootSum:   (whole + times · √root) / below   (1 + √5)/2, 2 − √3
// whole/below is in lowest terms, and so are whole, times and below together.
struct ExactNumber {
    enum class Form { Fraction, Root, Pi, RootSum };
    Form form = Form::Fraction;
    std::int64_t whole = 0;
    std::int64_t below = 1;  // at least 1
    std::int64_t root = 1;   // Root and RootSum: at least 2, without a square factor
    std::int64_t times = 0;  // RootSum: the number before √root, never 0

    bool operator==(const ExactNumber&) const = default;
};

// The largest number under a root: √1000, but not √1001.
inline constexpr std::int64_t kMaxRoot = 1000;
// A RootSum is a root of A x² + B x + C = 0 with whole numbers A, B and C up to this, without the
// sign. (1 + √5)/2 is a root of x² − x − 1 = 0.
inline constexpr std::int64_t kMaxQuadratic = 100;

// The exact number that `value` is, if it is one of the forms above. Values are calculated as
// decimals (doubles), so a form counts if it is at most 10^-14 times |value| away, as with >Frac
// (calc/expr/fraction.hpp; decision D19 in docs/02-architecture.md). A fraction, and the fraction
// before π or √root, has at most 6 digits above and 4 below, as with >Frac; for a root, whole² ·
// root does. So 3√2 is found for 4.242640687119285, but nothing for e, ln(2) or √2 + √3.
std::optional<ExactNumber> find_exact(double value);

// The number set as a textbook sets it: √3 over 2 for √3/2.
Formula exact_formula(const ExactNumber& number);

// The number as text: "3√2", "-9/4", "π/6", "(1 + √5)/2". The minus is "−" (U+2212) with
// `real_minus`, as the graph writes it, or else "-", as the text of a result has it.
std::string exact_text(const ExactNumber& number, bool real_minus = false);

// The number as it could be typed into a line: "3sqrt(2)", "-9/4", "pi/6", "(1+sqrt(5))/2".
std::string exact_input(const ExactNumber& number);

// The number that is `k` steps of `step` after `from`, as it can be typed into a line: "0.3" for 3
// steps of 0.1 after 0, "pi/2" for 3 of pi/6, "2/3" for 2 of 1/3. A slider that goes in steps
// writes such numbers (step 22). Always a decimal if `decimal`: "0.5" and not "1/2".
std::string step_text(double from, double step, double k, bool decimal);

// Whether the decimal that a result shows (at most 10 digits) is exactly the number: 2.25 for
// 9/4, but not 0.3333333333 for 1/3, nor any decimal for a root or π.
bool shows_exactly(const ExactNumber& number);

// A value as a result of the sheet: the exact number first, then the decimal, as in
// "3√2 ≈ 4.242640687" and "−9/4 = −2.25". Only the decimal if `decimal` (the line uses a number
// with a decimal point), if there is no exact number, if it is a whole number, or if its formula
// is `typed` (what the line says already, as for sqrt(2) and 9/4). `known` is the exact number,
// if it was calculated exactly; otherwise it is looked for with find_exact().
struct ShownValue {
    Formula formula{};
    std::string text{};                 // "3√2 ≈ 4.242640687", with "-" for minus
    std::vector<std::string> copies{};  // what a copy gives: "3√2", then "4.242640687"
    std::string name{};                 // "x" for x = 3√2
    std::size_t numbers = 1;            // 2 for −1 ± 2i, whose copies are two numbers each time
};
ShownValue shown_value(double value, bool decimal, const Formula* typed = nullptr,
                       const std::optional<ExactNumber>& known = std::nullopt);

// The value with a name before it: "x = 2".
ShownValue with_name(std::string_view name, ShownValue value);
// Words as a result: "No solution".
ShownValue shown_words(std::string words);

// A number that is not real as a result of the sheet (step 23): "1/2 + √3/2 i ≈ 0.5 +
// 0.8660254038i", exact only if both of its parts are. Nothing if it is `typed` like this already,
// as 3 + 4i is. With `both`, it is this number and the one with the other sign before its i:
// "−1 ± 2i". `known_re` and `known_im` are the exact numbers, if they were calculated exactly.
struct ComplexParts {
    Complex value{};
    std::optional<ExactNumber> known_re{};
    std::optional<ExactNumber> known_im{};
    bool both = false;
};
std::optional<ShownValue> shown_complex(const ComplexParts& number, bool decimal,
                                        const Formula* typed = nullptr);
// The same number by its distance from 0 and its angle, which is always in radians: "≈ √26
// e^(0.1973955598i)" for 5 + i, "= 2e^(πi/3)" for 1 + √3 i. A copy has no = or ≈. Nothing if it is
// `typed` like this already, as e^(2i) is.
std::optional<ShownValue> shown_polar(const Complex& value, bool decimal,
                                      const Formula* typed = nullptr);

// A point as a result of the sheet: "(√2/2, 1/2)", exact where there is an exact number; or if the
// line says that already, "(0.7071067812, 0.5)". `typed_x` and `typed_y` are what it says. Nothing
// if it says the decimals already, as (2, 3) does.
std::optional<ShownValue> shown_point(double x, double y, bool decimal, const Formula& typed_x,
                                      const Formula& typed_y);

// A list as a result of the sheet (step 23): "[7, 11, 17, 27]". Exact numbers come first, if all of
// them are exact, and then decimals: in one row, "[1/2, 3/4] = [0.5, 0.75]", or if that is too long
// in two. If there is no room for all of the decimals, they have fewer digits, "≈
// [1.3529, 2.7647]"; and of a long list only the first numbers and the last one are shown, "[1, 2,
// 3, …, 100]". A copy has all of it. `typed` is what the line says already.
struct ShownList {
    std::vector<ShownValue> rows{};
    bool cut = false;  // whether there are numbers that are not shown
};
ShownList shown_list(std::span<const double> numbers, bool decimal, const Formula& typed);

// A matrix as a result of the sheet (step 23): its numbers, one row after the other, each exact
// where that is `known`. They are shown exactly if all of them can be and have room, "[1/3, 1/3;
// 1/3, -2/3]", or else as decimals, with fewer digits if there is no room: "≈ [0.3333, 0.6667]".
// Of a large matrix only the first rows and columns and the last ones are shown. A copy has all of
// it, first exactly and then as decimals. `typed` is what the line says already.
struct ShownMatrix {
    ShownValue value{};
    bool cut = false;  // whether there are numbers that are not shown
};
ShownMatrix shown_matrix(std::span<const double> numbers,
                         std::span<const std::optional<ExactNumber>> known, std::size_t columns,
                         bool decimal, const Formula& typed);

// The text for a coordinate of a point that the graph marks, if it should be exact: "√3", "1/3",
// "−π/2". Nothing if there is no exact number, or if it is a fraction with at most 6 digits as a
// decimal, such as 1.5 and −2.25: the graph writes those as decimals.
std::optional<std::string> exact_label(double value);

// A number in a sentence: "π/2", "−3" or "0.7390851332". An exact number only if it is short: not
// "501π/500".
std::string shown_number(double value);
std::string shown_number(const Complex& value);  // "3 + 4i", "−√3 i"

}  // namespace calc::sheet
