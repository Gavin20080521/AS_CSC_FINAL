// The sheet of calc/sheet/sheet.hpp for languages that can call C but not C++. Swift reads this
// header as the module CalcSheetC (module.modulemap).
//
// A CalcSheet never changes: when a line changes, the app makes a new one. All that the functions
// return belongs to the sheet and is valid until calc_sheet_destroy(). Text is UTF-8. A pointer is
// never NULL, unless a comment says so or it points to 0 things. `line` counts from 0 and must be
// less than the number of lines.
#ifndef CALC_SHEET_H
#define CALC_SHEET_H

#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct CalcSheet CalcSheet;

// Reads and calculates the lines. Angles are in degrees or else in radians.
CalcSheet* calc_sheet_create(const char* const* texts, size_t count, bool degrees);
void calc_sheet_destroy(CalcSheet* sheet);

typedef enum CalcFormulaKind {
    CalcFormulaRow,          // the parts from left to right
    CalcFormulaNumber,       // text: digits and other signs, upright
    CalcFormulaName,         // text: a variable or a function of the sheet, italic
    CalcFormulaFunction,     // text: sin, Ans, upright
    CalcFormulaOperator,     // text: + − · × =, with a little space on both sides
    CalcFormulaSpace,        // a thin space
    CalcFormulaFraction,     // 2 parts: above and below the line
    CalcFormulaPower,        // 2 parts: the base, and what is raised
    CalcFormulaSubscript,    // 2 parts: the name, and what is lowered
    CalcFormulaRoot,         // 1 part; or 2, and the second is the 3 of a cube root
    CalcFormulaParentheses,  // 1 part, between ( and )
    CalcFormulaAbsolute,     // 1 part, between | and |
    CalcFormulaText,         // words, as in "No solution"
    CalcFormulaIntegral      // 4 parts: the lower end, the upper end, what is integrated, and the
                             // name of its x, set as ∫ with the ends, then it, then dx
} CalcFormulaKind;

// A formula the way a textbook sets it.
typedef struct CalcFormula {
    CalcFormulaKind kind;
    const char* text;  // empty for the kinds that have parts
    const struct CalcFormula* parts;
    size_t part_count;
} CalcFormula;

typedef enum CalcLineKind {
    CalcLineEmpty,
    CalcLineUnfinished,  // there is no result yet, but nothing is wrong either
    CalcLineWrong,
    CalcLineNumber,    // 2 + 3
    CalcLineVariable,  // a = 3
    CalcLineFunction,  // f(x) = x^2
    CalcLineCurve,     // y = x^2 or x^2
    CalcLineEquation   // x^2 = 2 or 2^10 = 1024
} CalcLineKind;

// A row of what an equation shows, one under the other: "x = −√2 ≈ −1.414213562", "k ∈ ℤ",
// "No solution", "true".
typedef struct CalcRow {
    const CalcFormula* formula;
    const char* text;           // the same as plain text
    const char* const* copies;  // what a copy gives: "-sqrt(2)", then "-1.414213562"
    size_t copy_count;
} CalcRow;

// A solution of an equation: `value`, or if `period` is not 0, value + k · period for every whole
// number k, as for sin(x) = 1/2.
typedef struct CalcSolution {
    double value;
    double period;
} CalcSolution;

// A line that is just an integral, as ∫(x^2, 0, 1) or A = ∫(x^2, 0, 1): what the graph needs to
// shade it. Its value is the line's `value`. One without a value, such as an infinite one, is here
// too if its ends have values: the line's `message` says what is wrong with it.
typedef struct CalcIntegral {
    double from;  // the ends, as calculated
    double to;
    double area;            // between the curve and the x axis, all positive; NaN if not known
    bool below;             // part of the area is below the x axis
    const char* area_text;  // "1/2 = 0.5", or "" if the area is not known
    const char* variable;   // "x", or "t" in ∫(4.9t^2, 0, 2)
    // For f(x) - g(x), where f and g are functions of the sheet: `between` is true, and `first`
    // and `second` are their lines. The graph shades between their curves.
    bool between;
    size_t first;
    size_t second;
    // Where the ends are in the text of the line, in bytes: from `start` up to `end`. They can be
    // dragged if they are numbers, or such as pi and sqrt(3), but not if they use names.
    size_t from_start;
    size_t from_end;
    size_t to_start;
    size_t to_end;
    bool from_draggable;
    bool to_draggable;
} CalcIntegral;

typedef struct CalcLine {
    CalcLineKind kind;
    const char* name;            // what the line defines, or ""
    const char* message;         // why there is no result, or ""
    const char* const* missing;  // names that only need a line such as a = 1
    size_t missing_count;
    const CalcFormula* formula;  // the line; NULL if it cannot be read
    const CalcFormula* result;   // the value for the user; NULL if there is none to show
    const char* result_text;     // the same as plain text, or ""
    const char* const* copies;   // the result as a copy gives it: "3√2", then "4.242640687"
    size_t copy_count;           // how many texts `copies` has
    double value;                // of a number or a variable, or else NaN
    bool has_curve;
    bool adjustable;  // a = 3: a slider can change it
    bool decimal;     // the line uses a number such as 2.5: its values are only decimals
    // An equation: the rows that it shows instead of `result`, its solutions, sorted, and what it
    // solves for: "x", another name, or "" if it has no unknown and the row says whether it is
    // true.
    const CalcRow* rows;
    size_t row_count;
    const CalcSolution* solutions;
    size_t solution_count;
    const char* unknown;
    const CalcIntegral* integral;  // NULL if the line is not just an integral
} CalcLine;

CalcLine calc_sheet_line(const CalcSheet* sheet, size_t line);

// The curve of the line at one x. NaN if it has no value there, or if the line has no curve.
double calc_sheet_value(const CalcSheet* sheet, size_t line, double x);

// The slope of that curve at one x, from its derivative. NaN if it has none there, as |x| at 0.
double calc_sheet_slope(const CalcSheet* sheet, size_t line, double x);

typedef struct CalcPoint {
    double x;
    double y;
} CalcPoint;

// The curve of the line from x = `from` to x = `to`, as points to connect with straight lines. NaN
// for y ends a piece. `count` points are at equal distances, at least 2, and more are added where
// the curve ends or jumps. Changes of y below `smallest_jump` are not looked at closely. The points
// are valid until the next call with this sheet.
const CalcPoint* calc_sheet_curve(CalcSheet* sheet, size_t line, double from, double to,
                                  size_t count, double smallest_jump, size_t* point_count);

// The y to show for x from `from` to `to`, so that the curve can be seen well. False if the curve
// has no values there, or if the line has no curve.
bool calc_sheet_good_range(const CalcSheet* sheet, size_t line, double from, double to, double* low,
                           double* high);

typedef enum CalcPointKind {
    CalcPointZero,
    CalcPointMaximum,
    CalcPointMinimum,
    CalcPointIntersection
} CalcPointKind;

typedef struct CalcSpecialPoint {
    double x;
    double y;
    CalcPointKind kind;
    size_t line;   // the curve
    size_t other;  // the other curve of an intersection
} CalcSpecialPoint;

// The zeros, maxima and minima of the curves of `lines` from x = `from` to x = `to`, and where
// they cross the curves of `others`; for a line with an integral, the zeros, maxima and minima of
// what it integrates. `count` values at equal distances are looked at, at least 3;
// a change of y that is 10^9 times smaller than `y_scale`, the height of the graph, does not count.
// Jumps are never points. The points are valid until the next call with this sheet.
const CalcSpecialPoint* calc_sheet_points(CalcSheet* sheet, const size_t* lines, size_t line_count,
                                          const size_t* others, size_t other_count, double from,
                                          double to, size_t count, double y_scale,
                                          size_t* point_count);

// What the integral of the line integrates, at one x, or from x = `from` to x = `to` as points,
// as calc_sheet_curve() gives them. NaN, or no points, if the line has no `integral`. The graph
// shades between it and the x axis. The points are valid until the next call with this sheet.
double calc_sheet_integrand_value(const CalcSheet* sheet, size_t line, double x);
const CalcPoint* calc_sheet_integrand_curve(CalcSheet* sheet, size_t line, double from, double to,
                                            size_t count, double smallest_jump,
                                            size_t* point_count);

// The text for a coordinate of a point that the graph marks, if it should be exact, such as "√3",
// "1/3" or "−π/2" (docs/07-mac-app.md, section 3, step 20). False if the graph should write it as a
// decimal: if there is no exact number, or if it is a decimal of at most 6 digits, such as 1.5.
// Only for lines that are not `decimal`. `text` gets at most `size` bytes, with a 0 at the end.
bool calc_exact_label(double value, char* text, size_t size);

// The number as it can be typed into a line, if it is exact: "sqrt(3)", "pi/2", "-1/3", "2". The
// end of an integral that is dragged onto a zero such as √3 becomes this. False if there is none;
// `text` gets at most `size` bytes, with a 0 at the end.
bool calc_exact_input(double value, char* text, size_t size);

#ifdef __cplusplus
}
#endif

#endif
