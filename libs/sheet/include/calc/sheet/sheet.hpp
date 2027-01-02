#pragma once

#include <array>
#include <cstddef>
#include <limits>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "calc/expr/trig.hpp"
#include "calc/sheet/complex.hpp"
#include "calc/sheet/curve.hpp"
#include "calc/sheet/equation.hpp"
#include "calc/sheet/evaluator.hpp"
#include "calc/sheet/exact.hpp"
#include "calc/sheet/formula.hpp"
#include "calc/sheet/points.hpp"
#include "calc/sheet/problem.hpp"
#include "calc/sheet/reader.hpp"
#include "calc/sheet/special.hpp"
#include "calc/sheet/statistics.hpp"
#include "calc/sheet/table.hpp"
#include "calc/stats/distribution.hpp"

namespace calc::sheet {

enum class LineKind {
    Empty,
    Unfinished,  // there is no result yet, but nothing is wrong either: "2+", or 2a on a sheet
                 // where nothing defines a
    Wrong,       // `problem` says why
    Number,      // 2 + 3 or f(2)
    Variable,    // a = 3
    Function,    // f(x) = x^2
    Curve,       // y = x^2, or only x^2
    Equation,    // x^2 = 2, or 2^10 = 1024: `rows` says what solves it, or whether it is true
    Points,      // (2, 3), P = (2, 3), or (1, 2), (3, 4), which the graph shows (step 22)
    // v = u + a t, where v and t are columns of a table: `fit` and `rows` say what u and a are
    // (step 22). If the graph has a curve of it, the kind is Function or Curve instead.
    Fit,
    Distribution,  // X ~ N(100, 15): `name` is a random variable (step 23)
    List,          // [3, 5, 8] or L = 2v + 1: `rows` has its numbers
    Matrix,        // [2, 1; 1, -1] or B = A^-1
    Statistics,    // stats(v)
    Histogram,     // histogram(v, 5)
    BoxPlot        // boxplot(v)
};

// A line that is just an integral, as ∫(x^2, 0, 1) or A = ∫(x^2, 0, 1) are: what the graph needs
// to shade it (step 20). The value is the line's `value`.
struct LineIntegral {
    // The ends, as calculated. An integral without a value, such as an infinite one, has them too:
    // the graph shows them, so that an end that was dragged too far can be dragged back.
    double from = std::numeric_limits<double>::quiet_NaN();
    double to = std::numeric_limits<double>::quiet_NaN();
    // Between the curve and the x axis, all of it counted positive; NaN if it is not known, as
    // when the curve crosses the axis too often.
    double area = std::numeric_limits<double>::quiet_NaN();
    bool below = false;       // part of the area is below the x axis
    std::string area_text{};  // "1/2 = 0.5"; empty if the area is not known
    std::string variable = "x";
    // For f(x) - g(x), where f and g are functions of the sheet: their lines. The graph shades
    // between their curves.
    std::optional<std::size_t> first{};
    std::optional<std::size_t> second{};
    // Where the ends are in the text of the line, in bytes, from `start` up to `end`; and whether
    // they can be dragged on the graph: a number, or pi or sqrt(3), but not a name of the sheet.
    std::size_t from_start = 0;
    std::size_t from_end = 0;
    std::size_t to_start = 0;
    std::size_t to_end = 0;
    bool from_draggable = false;
    bool to_draggable = false;
};

// A result that is most likely not what was meant: that of sin(30) where angles are in radians, of
// sin(pi/6) where they are in degrees (step 21), or of u · v for two vectors (step 23).
struct LineHint {
    // "30 radians, not 30°", "π/6 degrees, not radians", or "Number by number. For vectors:"
    std::string message{};
    // The line as it was most likely meant, "sin(30°)" or "dot(u, v)", and what the button that
    // writes it says, "Write 30°" or "dot(u, v)". Both are empty if there is nothing to write.
    std::string written{};
    std::string write_button{};
    // The same for another meaning, "cross(u, v)", or both are empty.
    std::string other_written{};
    std::string other_button{};
    // What the button that changes the unit of the whole sheet says, "Use Degrees". Empty if that
    // would not help.
    std::string use_button{};
};

// A line that fits a formula to a table: it has letters without a value, or shows how well a
// formula with all of its values fits. `rows` has the numbers that were found (step 22).
struct LineFit {
    std::size_t table = 0;  // its index in tables()
    // The column whose points the curve goes through: v, or T for T^2 = k L. Nothing if there is
    // no curve because the line uses more columns.
    std::optional<std::size_t> column{};
    std::size_t points = 0;  // how many of them it goes by
    // 1 − Σ(y − fit)²/Σ(y − mean)², as "0.9995", or with more digits if that is almost 1:
    // "0.999996". "1" only if the curve goes through all the points. Empty if all y are the same.
    double r_squared = std::numeric_limits<double>::quiet_NaN();
    std::string r_squared_text{};
    std::string r_text{};  // the same for the r of a straight line, or ""
    // y = a b^x, a e^(k x) and a x^n are fitted to ln y, as on a TI-84, or if the user wants, to y
    // itself. Not if that is the only way, as for others or if a y is not above 0.
    bool of_ln = false;
    bool has_choice = false;
    Formula y{};              // what the formula is fitted to: the left side of the line
    Formula ln_y{};           // "ln(y)", if there is a choice
    std::string copied{};     // "v = 0.3070909091 + 1.936848485t"
    Formula label{};          // the same with 4 digits, for the graph
    std::string residuals{};  // the heading of a column with what is left over: "v - v(t)"
    // What else to know: "a stays 2", "Row 1 is left out, because ln(t) has no value there".
    std::vector<std::string> notes{};
    // For a list of formulas: why this is none for these points, in a word or two, "needs t > 0".
    std::string unsuitable{};
};

// A line that is just a probability, as P(85 < X < 115), p = P(X > 130), 1 - P(X = 0) and
// P(X < a) = 0.95 are: what the graph needs to shade it (step 23).
struct LineProbability {
    stats::Distribution distribution{};  // of the random variable
    std::string variable{};              // "X"
    // The line that says how it is distributed. Nothing for Z, which is N(0, 1) without one.
    std::optional<std::size_t> line{};
    stats::Range range{};  // the X that count
    bool outside = false;  // 1 - P( ): all the others count
    bool exactly = false;  // P(X = 3)
    // Where the ends are in the text of the line, and whether they can be dragged, as for a
    // LineIntegral. For P(|X| < 2), the 2 is the end `to`.
    std::size_t from_start = 0;
    std::size_t from_end = 0;
    std::size_t to_start = 0;
    std::size_t to_end = 0;
    bool from_draggable = false;
    bool to_draggable = false;
};

// What to know about a line that is right, and what else could have been meant (step 23): "mean
// 100, standard deviation 15", and a button "15 Is the Variance"; or "100 numbers" for a list that
// is cut short. A click on the button makes the line `written`. Both are empty if there is none.
struct LineNote {
    std::string message{};
    std::string button{};
    std::string written{};
};

// One line of a sheet, and everything that the app shows for it.
struct Line {
    std::string text{};  // as it was typed
    LineKind kind = LineKind::Empty;
    std::string name{};  // what the line defines: "a" in a = 3, "f" in f(x) = x^2, "P" in P(2, 3)
    // The name that stands for any number in the line: x, the t of f(t) = t^2, or what an equation
    // is solved for.
    std::string parameter = "x";
    // Unfinished and Wrong: what to tell the user. A curve that has no value for any x, as
    // y = 1/0, has a problem too. Others have an empty one.
    Problem problem{};
    // The names without a value in the line, if all that is missing is a line such as a = 1 for
    // each of them.
    std::vector<std::string> missing{};
    // The names in the line that other lines or the columns of a table stand for: a and f in
    // a f(2), y in y(2), and "Ans" if it goes on from the result above, which is that of
    // `ans_line`.
    std::vector<std::string> needs{};
    std::optional<std::size_t> ans_line{};
    std::optional<double> value{};  // Number and Variable
    // Number and Variable: the value, if it is not a real number, as 3 + 4i is not; `value` is
    // empty then. `polar` is the same number with its angle, "≈ 5e^(0.927295218i)" (step 23).
    std::optional<Complex> complex{};
    std::optional<ShownValue> polar{};
    std::optional<Formula> formula{};  // the line as a textbook sets it, once it can be read
    // The value for the user. Nothing if the line only says the value itself, as a = 3 does.
    std::optional<Formula> result{};
    std::string result_text{};  // the same as plain text, such as "2.25" or "1.5e20"
    // The result as a copy gives it, each of which reads back as the same: "3√2" and
    // "4.242640687", or "3x^2 - 3" for f'(x). Empty if there is no result.
    std::vector<std::string> copies{};
    bool adjustable = false;  // a = 3: a name and a plain number, so a slider can change it
    // a = 3 and a = pi/6: a name and a number that no other line has a part in. A slider that goes
    // in steps of pi/6 can change it as well (step 22). `points` too that no other line can move,
    // such as (2, 3), and those of w = 3 + 4i and z^2 = -4.
    bool constant = false;
    // The line, or a line that it uses, has a number with a decimal point, such as 2.5, or one
    // with an exponent, such as 2e5: its results are only decimals, never 3√2 or 1/3 (step 20).
    bool decimal = false;
    // Equation: what is known about it, one row under the other: "x = −√2 ≈ −1.414213562", "No
    // solution", "true"; or nothing if the line says it already, as x = 2 does. `result_text`
    // has them all, with "; " between them.
    std::vector<ShownValue> rows{};
    // How many of the last rows are one solution of 2x + y = 5, x - y = 1, or of other equations
    // with more than one unknown: x = 2 and y = 1. A brace says that they belong together, and in
    // `result_text` there is a comma between them. 0 if each row is something for itself.
    std::size_t joined = 0;
    std::vector<Solution> solutions{};  // Equation: the real ones, sorted
    std::string unknown{};  // Equation: "x", or the one name without a value; "" if there is none
    // Equation with real solutions and others: what the button says that adds the others to `rows`,
    // "Show 2 Complex Solutions", or takes them away, "Show Only Real Solutions" (step 23).
    std::string complex_button{};
    // Points: where they are. `rows` has them too, "(2, 4)" for (a, a^2), if the line does not say
    // their numbers itself. If there is a problem with one, as in (1, 2), (3, the line has those
    // before it, for the graph. The one of w = 3 + 4i is (3, 4), and the solutions of z^2 = -4 are
    // at (0, 2) and (0, -2).
    std::vector<Point> points{};
    std::optional<LineIntegral> integral{};
    // The line of the y in y', y(2) or ∫(y, 0, 1): the nearest one above that starts with y =, as
    // y = x^2 does, or if there is none, the nearest one below. Lines that use such a y themselves
    // do not count.
    std::optional<std::size_t> y_line{};
    // A curve: what the graph calls it, "f" for f(x) = x^2, "f'" for f'(x) and "y'" for y'. Empty
    // if it has no name, as y = x^2 and x^2.
    std::string curve_name{};
    // v = u + a t with two columns of a table: what was found, and the letters that the line looks
    // for, u and a. While it is typed, it can have the letters and no `fit` yet.
    std::optional<LineFit> fit{};
    std::vector<std::string> letters{};
    std::optional<LineHint> hint{};
    // The curve, a side of the equation or what the integral integrates has sin, cos or tan of
    // something that changes with x: in degrees, that can only be seen from −360 to 360.
    bool wave = false;
    // Whether the curve jumps, as y = P(X <= x) can do, or is only dots, as y = 10 nCr x is.
    CurveShape shape = CurveShape::Line;
    // Distribution: with the values of its numbers. If X is always a whole number, the graph shows
    // it as bars, or else as a curve.
    std::optional<stats::Distribution> distribution{};
    std::optional<LineProbability> probability{};
    std::optional<LineNote> note{};
    // A line that would give this one what it needs: "X ~ N(0, 1)" for P(X < 3). Or empty.
    std::string added{};
    // List: its numbers. A row of a table without a number is NaN.
    ListPtr list{};
    std::optional<LineStatistics> statistics{};
    std::optional<LineHistogram> histogram{};
    std::optional<LineBoxPlot> box_plot{};

    bool has_curve() const {
        return kind == LineKind::Function || kind == LineKind::Curve ||
               (kind == LineKind::Distribution && distribution &&
                !stats::is_discrete(distribution->kind));
    }
};

// A sheet of lines, as the Mac app shows it. The rules for what a line can say are in
// docs/07-mac-app.md, section 3. The order of the lines does not matter, except that a line that
// starts with an operator, such as "*2", goes on from the result above it.
//
// A sheet never changes: when a line changes, the app makes a new one.
class Sheet {
  public:
    // Reads and calculates all the lines, and the tables between them. The line of a table has no
    // text; it is only the place of the table. `fitted_itself` are the lines that should fit y and
    // not ln y (LineFit::of_ln), and `all_solutions` those that should also show solutions that are
    // not real (Line::complex_button).
    Sheet(const std::vector<std::string>& texts, expr::AngleMode angle_mode,
          const std::vector<PlacedTable>& tables = {},
          const std::vector<std::size_t>& fitted_itself = {},
          const std::vector<std::size_t>& all_solutions = {});

    const std::vector<Line>& lines() const { return lines_; }
    const std::vector<Table>& tables() const { return tables_; }  // in the order they were given
    // What the lines define. read_typed() and the editor need it to show a line as it is
    // calculated: whether ab is one name, or a times b. In a line that fits a formula to a table,
    // the names of the columns are known too.
    const Names& names() const { return names_; }
    const Names& names(std::size_t i) const;
    // The lines that say what y is in others, as y = x^2 does (Line::y_line).
    const std::vector<std::size_t>& y_lines() const { return y_lines_; }

    // What to type on a line below line `i`, which has a curve, for the derivative of that curve:
    // "f'(x)" below f(x) = x^2 and "f''(x)" below f'(x), "y'" below y = x^2, and "(x^2)'" below
    // x^2. And what to type in an integral for the curve itself: "f(x)", "y" or "x^2". Empty if
    // there is no such text, as for a derivative after the ninth, or for a curve of steps or dots.
    std::string derivative_text(std::size_t i) const;
    std::string integrand_text(std::size_t i) const;
    // What to type below X ~ N(100, 15) for a first probability: "P(85 < X < 115)", from one
    // standard deviation below the mean to one above it. Empty for other lines.
    std::string probability_text(std::size_t i) const;
    // A name for a new random variable: "X", or "T" for Student's t, or the next letter that means
    // nothing yet.
    std::string random_name(stats::DistributionKind kind) const;
    // What to type for it, for the list of distributions to choose from: "X ~ N(0, 1)" and
    // "P(-1 < X < 1)".
    std::array<std::string, 2> random_texts(stats::DistributionKind kind) const;
    // A name for a new matrix: "A", or the next letter that means nothing yet.
    std::string matrix_name() const;
    // The headings of a table with the values of that curve: "x" and "f(x)", "t" and "f(t)" for
    // f(t) = t^2, "x" and "y(x)" for y = x^2. For X ~ B(10, 1/4) "x", "P(X=x)" and "P(X<=x)", from
    // 0 to 10. Empty if line `i` has neither.
    struct TableHeadings {
        std::string x{};
        std::string curve{};
        std::string second{};
        std::optional<TypedSteps> steps{};  // if it is not the graph that says where it begins
    };
    TableHeadings table_headings(std::size_t i) const;
    // Lines that fit a formula to a column of a table, for a list to choose from: first
    // "v = m t + b", then others. Their letters are those that no line uses, so m1 and b1 if m has
    // a value. None for the first column, and for one such as f(x).
    std::vector<std::string> fit_texts(std::size_t table, std::size_t column) const;
    // A line with the statistics of a column: "stats(v)", or "stats(v, f)" if another column says
    // how often each number is there. "" for one with words.
    std::string statistics_text(std::size_t table, std::size_t column) const;
    // Whether a column says how often the numbers of the others are there: it is called f, freq or
    // frequency, has no unit, and its numbers can be that.
    bool is_frequency(std::size_t table, std::size_t column) const;
    // A line with the statistics of the list in line `i`: "stats(L)", or "stats([3, 5, 8])" if it
    // has no name. "" for other lines.
    std::string statistics_text(std::size_t i) const;
    // Lines that draw the numbers of a line stats(v): "histogram(v, 5)" with bars of a good width,
    // and "boxplot(v)". "" for other lines.
    std::string histogram_text(std::size_t i) const;
    std::string box_plot_text(std::size_t i) const;

    // Whether a line has sin, asin or another function of angles, or a °: then the user should see
    // whether angles are in radians or in degrees.
    bool uses_angles() const { return uses_angles_; }

    // The curve of line `i` at one x. NaN if it has no value there, or if the line has no curve.
    double value_at(std::size_t i, double x) const;
    // The slope of that curve at one x, from its derivative (derivative.hpp). NaN if there is
    // none, as for |x| at 0.
    double slope_at(std::size_t i, double x) const;
    // See trace() and good_range() in curve.hpp. Nothing if the line has no curve. If its shape is
    // Dots, the points are those with a whole number x, to be shown as they are.
    std::vector<Point> curve(std::size_t i, double from, double to, std::size_t count,
                             double smallest_jump) const;
    std::optional<Range> good_range(std::size_t i, double from, double to) const;
    // What the integral of line `i` integrates, at one x, or as a curve (see curve()): the graph
    // shades between it and the x axis. NaN, or nothing, if the line has no `integral`.
    double integrand_at(std::size_t i, double x) const;
    std::vector<Point> integrand_curve(std::size_t i, double from, double to, std::size_t count,
                                       double smallest_jump) const;
    // The zeros, maxima and minima of the curves of `lines`, and where they cross the curves of
    // `others`, each pair once (see points.hpp). For a line with an integral, the zeros, maxima
    // and minima of what it integrates, where a dragged end of the integral stops. Other lines
    // without a curve are left out, and curves that jump or are only dots. The curve of X ~ N(0, 1)
    // has only crossings.
    std::vector<SpecialPoint> points(std::span<const std::size_t> lines,
                                     std::span<const std::size_t> others,
                                     const Search& search) const;

  private:
    // The derivative of what line `i` draws, or null if there is none.
    const Prepared* slope_of(std::size_t i) const;
    // What line `i` draws: its curve, or what its integral integrates.
    const Prepared& drawn(std::size_t i) const;
    // What the curve of line `i` is, as it is typed: "x^2" in y = x^2 and in x^2.
    std::string body_text(std::size_t i) const;
    std::string letter_beside(const Line& line) const;
    // How a line names a column, "" for one with words; and what is between the ( ) of stats( ).
    std::string column_text(std::size_t table, std::size_t column) const;
    std::string inside_statistics(std::size_t i) const;

    expr::AngleMode angle_mode_;
    bool uses_angles_ = false;
    Names names_;
    // For the lines that know other names: those with a fit, and equations such as x y = 6
    std::map<std::size_t, Names> own_names_;
    std::vector<Line> lines_;
    std::vector<Table> tables_;
    std::vector<Prepared> curves_;      // for each line, what its curve shows
    std::vector<Prepared> integrands_;  // for each line, what its integral integrates
    std::vector<std::size_t> y_lines_;
    // For each line, the derivative of its curve, made when it is first needed. A Prepared without
    // an expression if there is none.
    mutable std::vector<std::optional<Prepared>> slopes_;
};

}  // namespace calc::sheet
