#pragma once

#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "calc/expr/trig.hpp"
#include "calc/sheet/curve.hpp"
#include "calc/sheet/equation.hpp"
#include "calc/sheet/evaluator.hpp"
#include "calc/sheet/exact.hpp"
#include "calc/sheet/formula.hpp"
#include "calc/sheet/points.hpp"

namespace calc::sheet {

enum class LineKind {
    Empty,
    Unfinished,  // there is no result yet, but nothing is wrong either: "2+", or 2a on a sheet
                 // where nothing defines a
    Wrong,       // `message` says why
    Number,      // 2 + 3 or f(2)
    Variable,    // a = 3
    Function,    // f(x) = x^2
    Curve,       // y = x^2, or only x^2
    Equation     // x^2 = 2, or 2^10 = 1024: `rows` says what solves it, or whether it is true
};

// One line of a sheet, and everything that the app shows for it.
struct Line {
    std::string text{};  // as it was typed
    LineKind kind = LineKind::Empty;
    std::string name{};     // what the line defines: "a" in a = 3, "f" in f(x) = x^2
    std::string message{};  // Unfinished and Wrong: what to tell the user. Can be empty
    // The names without a value in the line, if all that is missing is a line such as a = 1 for
    // each of them.
    std::vector<std::string> missing{};
    std::optional<double> value{};     // Number and Variable
    std::optional<Formula> formula{};  // the line as a textbook sets it, once it can be read
    // The value for the user. Nothing if the line only says the value itself, as a = 3 does.
    std::optional<Formula> result{};
    std::string result_text{};  // the same as plain text, such as "2.25" or "1.5e20"
    // The result as a copy gives it, each of which reads back as the same: "3√2" and
    // "4.242640687", or "3x^2 - 3" for f'(x). Empty if there is no result.
    std::vector<std::string> copies{};
    bool adjustable = false;  // a = 3: a name and a plain number, so a slider can change it
    // The line, or a line that it uses, has a number with a decimal point, such as 2.5, or one
    // with an exponent, such as 2e5: its results are only decimals, never 3√2 or 1/3 (step 20).
    bool decimal = false;
    // Equation: what is known about it, one row under the other: "x = −√2 ≈ −1.414213562", "No
    // solution", "true"; or nothing if the line says it already, as x = 2 does. `result_text`
    // has them all, with "; " between them.
    std::vector<ShownValue> rows{};
    std::vector<Solution> solutions{};  // Equation: sorted
    std::string unknown{};  // Equation: "x", or the one name without a value; "" if there is none

    bool has_curve() const { return kind == LineKind::Function || kind == LineKind::Curve; }
};

// A sheet of lines, as the Mac app shows it. The rules for what a line can say are in
// docs/07-mac-app.md, section 3. The order of the lines does not matter, except that a line that
// starts with an operator, such as "*2", goes on from the result above it.
//
// A sheet never changes: when a line changes, the app makes a new one.
class Sheet {
  public:
    // Reads and calculates all the lines.
    Sheet(const std::vector<std::string>& texts, expr::AngleMode angle_mode);

    const std::vector<Line>& lines() const { return lines_; }

    // The curve of line `i` at one x. NaN if it has no value there, or if the line has no curve.
    double value_at(std::size_t i, double x) const;
    // The slope of that curve at one x, from its derivative (derivative.hpp). NaN if there is
    // none, as for |x| at 0.
    double slope_at(std::size_t i, double x) const;
    // See trace() and good_range() in curve.hpp. Nothing if the line has no curve.
    std::vector<Point> curve(std::size_t i, double from, double to, std::size_t count,
                             double smallest_jump) const;
    std::optional<Range> good_range(std::size_t i, double from, double to) const;
    // The zeros, maxima and minima of the curves of `lines`, and where they cross the curves of
    // `others`, each pair once (see points.hpp). Lines without a curve are left out.
    std::vector<SpecialPoint> points(std::span<const std::size_t> lines,
                                     std::span<const std::size_t> others,
                                     const Search& search) const;

  private:
    // The derivative of the curve of line `i`, or null if there is none.
    const Prepared* slope_of(std::size_t i) const;

    expr::AngleMode angle_mode_;
    std::vector<Line> lines_;
    std::vector<Prepared> curves_;  // for each line, what its curve shows
    // For each line, the derivative of its curve, made when it is first needed. A Prepared without
    // an expression if there is none.
    mutable std::vector<std::optional<Prepared>> slopes_;
};

}  // namespace calc::sheet
