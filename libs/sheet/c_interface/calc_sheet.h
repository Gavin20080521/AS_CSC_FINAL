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

// A table as it is typed (step 22). It never changes either: a cell that is typed makes a new one.
// Sheets can share it, and keep what they need of it.
typedef struct CalcTable CalcTable;

typedef struct CalcTypedColumn {
    const char* heading;
    const char* cells;  // from the top, with \n between them; "" for a column without any
} CalcTypedColumn;

// `steps` has three texts, "0", "2pi" and "pi/6" for x from 0 to 2π in steps of π/6, which are the
// first column then; or it is NULL.
CalcTable* calc_table_create(const CalcTypedColumn* columns, size_t count,
                             const char* const* steps);
void calc_table_destroy(CalcTable* table);

typedef struct CalcPlacedTable {
    size_t line;  // the table is in the place of this line, whose text is empty
    const CalcTable* table;
} CalcPlacedTable;

// What the user has chosen for a line with its button.
typedef struct CalcLineChoice {
    bool fitted_itself;  // y itself is fitted where that would be ln y (CalcFit.has_choice)
    bool all_solutions;  // the solutions that are not real are shown too (CalcLine.complex_button)
} CalcLineChoice;

// Reads and calculates the lines, and the tables between them. Angles are in degrees or else in
// radians. `choices` has one for each line, or it is NULL if nothing is chosen.
CalcSheet* calc_sheet_create(const char* const* texts, size_t count, bool degrees,
                             const CalcPlacedTable* tables, size_t table_count,
                             const CalcLineChoice* choices);
void calc_sheet_destroy(CalcSheet* sheet);

typedef enum CalcFormulaKind {
    CalcFormulaRow,        // the parts from left to right
    CalcFormulaNumber,     // text: digits and other signs, upright
    CalcFormulaName,       // text: a variable or a function of the sheet, italic
    CalcFormulaFunction,   // text: sin, Ans, upright
    CalcFormulaOperator,   // text: + − · × =, with a little space on both sides
    CalcFormulaSpace,      // a thin space
    CalcFormulaFraction,   // 2 parts: above and below the line
    CalcFormulaPower,      // 2 parts: the base, and what is raised
    CalcFormulaSubscript,  // 2 parts: the name, and what is lowered
    CalcFormulaRoot,       // 1 part; or 2, and the second is the 3 of a cube root
    CalcFormulaChoice,     // 2 parts, the 10 and the 3 of nCr(10, 3), one above the other between (
                           // and ). Or with the text "P" those of nPr(10, 3), lowered on both
                           // sides of a P
    CalcFormulaParentheses,  // 1 part, between ( and )
    CalcFormulaBrackets,     // 1 part, between [ and ]
    CalcFormulaAbsolute,     // 1 part, between | and |
    CalcFormulaText,         // words, as in "No solution"
    CalcFormulaIntegral,     // 4 parts: the lower end, the upper end, what is integrated, and the
                             // name of its x, set as ∫ with the ends, then it, then dx
    CalcFormulaSystem,       // equations, one below the other, with a brace in front of them
    CalcFormulaLines,        // formulas, one below the other: an equation and its solutions
    CalcFormulaMatrix        // the numbers of a matrix, one row after the other; text: how many
                             // columns there are
} CalcFormulaKind;

// A formula the way a textbook sets it.
typedef struct CalcFormula {
    CalcFormulaKind kind;
    const char* text;  // empty for the kinds that have parts, but for a Choice "C" or "P"
    const struct CalcFormula* parts;
    size_t part_count;
} CalcFormula;

// ---- A line as it is typed ----

typedef enum CalcTypedKind {
    CalcTypedDigit,         // of a number: 2, the point of 2.5, the e of 2e5
    CalcTypedLetter,        // a name of one letter: x, θ, π
    CalcTypedWord,          // one letter of a longer name: radius
    CalcTypedUpright,       // one letter of the name of a function, or of Ans
    CalcTypedLowered,       // of a name: the 0 of v0
    CalcTypedDifferential,  // the d of dx
    CalcTypedOperator,      // + − · between two things
    CalcTypedSign,          // the − of −2
    CalcTypedRelation,      // = < ≤ > ≥, also those of P(85 < X < 115)
    CalcTypedComma,
    CalcTypedNextRow,      // the comma between two equations of a system: what is behind it is one
                           // row lower, and there is a { before all of them
    CalcTypedDots,         // the … of [1, …, 10]
    CalcTypedMark,         // the ′ of f′(x), ° and !
    CalcTypedWrong,        // a sign without a meaning where it is, such as a ) without a (
    CalcTypedFraction,     // 2 rows: above and below the line
    CalcTypedPower,        // 1 row: the exponent. Its base is what comes before it
    CalcTypedRoot,         // 1 row; or 2, and the second is the 3 of root(8, 3)
    CalcTypedChoice,       // 2 rows: the 10 and the 3 of 10 nCr 3, one above the other in
                           // parentheses; or of 10 nPr 3, lowered on both sides of a P
    CalcTypedParentheses,  // a row for each part between commas
    CalcTypedBrackets,     // the same between [ and ]
    CalcTypedMatrix,       // a row for each box, from left to right, and then those below them
    CalcTypedBars,         // 1 row, between | and |
    CalcTypedIntegral      // 3 rows: the lower end, the upper end, what is integrated
} CalcTypedKind;

struct CalcTypedItem;

// Signs from left to right. An empty row that is not the whole line is shown as an empty box.
typedef struct CalcTypedRow {
    const struct CalcTypedItem* items;
    size_t count;
    size_t end;         // the place behind the last item; see CalcTypedItem.place
    bool after_result;  // the line goes on from the result above, as *2 does: a gray Ans is first
} CalcTypedRow;

typedef struct CalcTypedItem {
    CalcTypedKind kind;
    // What is seen: "x", "−", "π". Root: "3" for a cube root. Choice: "C" or "P". Integral: the x
    // of its dx, or "" if the dx is typed. Matrix: how many boxes are beside each other, "2".
    const char* text;
    bool space;   // the user has typed a space before it
    bool joined;  // it goes on with the name or the number of the item before it
    bool open;    // Parentheses, Brackets, Matrix and Bars: the ) is not typed yet: it is gray
    bool added;   // a · that nobody typed, which keeps two numbers apart
    const CalcTypedRow* rows;
    size_t row_count;
    // The number of the place before it. The places where the cursor can be are counted from left
    // to right, and those inside of an item come right after the one before it.
    size_t place;
    size_t from;  // where it is in the text of the line, in bytes: from `from` up to `to`
    size_t to;
} CalcTypedItem;

// ---- The results ----

// How a random variable is distributed (docs/07-mac-app.md, section 3, step 23).
typedef enum CalcDistributionKind {
    CalcNormal,
    CalcBinomial,
    CalcGeometric,
    CalcPoisson,
    CalcStudent,
    CalcChiSquared,
    CalcFisher,
    CalcUniform,
    CalcExponential
} CalcDistributionKind;
typedef struct CalcDistribution {
    CalcDistributionKind kind;
    double first;  // its numbers: 100 and 15 of N(100, 15)
    double second;
} CalcDistribution;

// Whether it only has whole numbers, so that the graph shows bars.
bool calc_distribution_is_discrete(CalcDistribution distribution);
// The curve at x, or for a discrete one P(X = x), the height of a bar: 0 if x is not whole.
double calc_distribution_density(CalcDistribution distribution, double x);
// What to show of it: x from `from` to `to`, and y up to `top`.
typedef struct CalcDistributionView {
    double from;
    double to;
    double top;
} CalcDistributionView;
CalcDistributionView calc_distribution_view(CalcDistribution distribution);

// 85 < X < 115, or X <= 3, where `from` is -infinity.
typedef struct CalcProbabilityRange {
    double from;
    double to;
    bool with_from;
    bool with_to;
} CalcProbabilityRange;
// P( ) of that range, or if `outside` 1 - P( ).
double calc_distribution_probability(CalcDistribution distribution, CalcProbabilityRange range,
                                     bool outside);

typedef enum CalcLineKind {
    CalcLineEmpty,
    CalcLineUnfinished,  // there is no result yet, but nothing is wrong either
    CalcLineWrong,
    CalcLineNumber,        // 2 + 3
    CalcLineVariable,      // a = 3
    CalcLineFunction,      // f(x) = x^2
    CalcLineCurve,         // y = x^2 or x^2
    CalcLineEquation,      // x^2 = 2 or 2^10 = 1024
    CalcLinePoints,        // (2, 3), P = (2, 3) or (1, 2), (3, 4)
    CalcLineFit,           // v = u + a t, where v and t are columns of a table, without a curve
    CalcLineDistribution,  // X ~ N(100, 15)
    CalcLineList,          // [3, 5, 8] or L = 2v + 1, where v is a column of a table
    CalcLineMatrix,        // [2, 1; 1, -1] or B = A^-1
    CalcLineStatistics,    // stats(v)
    CalcLineHistogram,     // histogram(v, 5)
    CalcLineBoxPlot        // boxplot(v)
} CalcLineKind;

typedef struct CalcPoint {
    double x;
    double y;
} CalcPoint;

// A row of what an equation shows, one under the other: "x = −√2 ≈ −1.414213562", "k ∈ ℤ",
// "No solution", "true"; or of what points show: "(√2, 1/2)".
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

// A line that fits a formula to a table: v = u + a t, where v and t are columns and u or a has no
// value. `rows` of the line has the numbers that were found. Or a formula with all of its values,
// v = 2 t + 1, and how well it fits.
typedef struct CalcFit {
    size_t table;  // its index among those that the sheet was made with
    // The column whose points the curve goes through: v, or T for T^2 = k L. Not if there is no
    // curve because the line uses more columns.
    bool has_column;
    size_t column;
    size_t points;               // how many of them it goes by
    double r_squared;            // NaN if there is none
    const char* r_squared_text;  // "0.9995", or ""
    const char* r_text;          // the same for the r of a straight line, or ""
    // y = a b^x, a e^(k x) and a x^n are fitted to ln y, as on a TI-84, or if the user wants, to y
    // itself. `has_choice` is false where only one of the two is possible.
    bool of_ln;
    bool has_choice;
    const CalcFormula* y;      // what is fitted: the left side of the line
    const CalcFormula* ln_y;   // "ln(y)"; NULL if there is no choice
    const char* copied;        // "v = 0.3070909091 + 1.936848485t", or "" if there are no numbers
    const CalcFormula* label;  // the same with 4 digits, for the graph; NULL if there are none
    const char* residuals;     // the heading of a column with what is left over: "v - v(t)", or ""
    const char* const* notes;  // "a stays 2", "Row 1 is left out, because ln(t) has no value there"
    size_t note_count;
    // For a list of formulas: why this is none for these points, "needs t > 0", or "".
    const char* unsuitable;
} CalcFit;

// A line that is just a P( ), such as P(85 < X < 115), 1 - P(X = 0) or P(X < a) = 0.95: what the
// graph shades.
typedef struct CalcProbability {
    CalcDistribution distribution;
    const char* variable;  // "X"
    // The line X ~ N(100, 15). Z can be N(0, 1) without one.
    bool has_line;
    size_t line;
    CalcProbabilityRange range;
    bool outside;  // what is not in the range
    bool exactly;  // P(X = 3), whose range is from 3 to 3
    // Where the numbers are in the text of the line, in bytes, as in CalcIntegral. For P(X = 3)
    // both are the 3. The same start and end for a number that is not there, as in P(X < 3).
    size_t from_start;
    size_t from_end;
    size_t to_start;
    size_t to_end;
    bool from_draggable;
    bool to_draggable;
} CalcProbability;

// One of the numbers that stats(v) shows, or of those about some chosen cells: "x̄", "mean" and
// "72.91666667".
typedef struct CalcStatistic {
    const char* sign;   // "n", "x̄", or "" for min and the like
    const char* label;  // "mean", "SD (sample)", or "" for n
    const char* text;   // "72.91666667", with − for minus; "—" if there is none
    const char* copy;   // the same as it can be typed, or ""
} CalcStatistic;
typedef struct CalcStatistics {
    const CalcStatistic* rows;
    size_t count;
    size_t first_count;  // so many are in the first of the two columns: n, x̄, s, σ and Σx
    // The table that all the numbers come from, if there is one.
    bool has_table;
    size_t table;
} CalcStatistics;

// The bars of histogram(v, 5). Bar i goes from (first + i) · width to (first + i + 1) · width,
// where `first` is a whole number, and it has the numbers that are greater than its left end or
// equal.
typedef struct CalcHistogram {
    double width;
    double first;
    const double* bars;  // how many numbers are in each of them
    size_t bar_count;
    double count;  // all the numbers
    bool has_table;
    size_t table;              // the one that they come from
    const CalcFormula* label;  // what they are: v, or v/2; NULL for [3, 5, 8]
} CalcHistogram;

// The box of boxplot(v): from Q1 to Q3, with a line at the median, and lines beside it from `from`
// to `to`. The numbers that are farther away are points of their own.
typedef struct CalcBoxPlot {
    double from;
    double lower;
    double median;
    double upper;
    double to;
    const double* outliers;  // from small to large, each once
    size_t outlier_count;
    const CalcStatistic* rows;  // min, Q1, median, Q3 and max, as texts
    size_t row_count;
    double count;  // all the numbers
    bool has_table;
    size_t table;
    const CalcFormula* label;  // what they are, as for a histogram
} CalcBoxPlot;

// What is written below a line in gray, although it has a result: "mean 100, standard deviation
// 15". All of it is "" if there is nothing to say.
typedef struct CalcNote {
    const char* message;
    // A button beside it, "15 Is the Variance", and the text of the line after a click on it.
    const char* button;
    const char* written;
} CalcNote;

// A result that is most likely not what was meant: that of sin(30) where angles are in radians, of
// sin(pi/6) where they are in degrees, or of u · v for two vectors. The message is "" if there is
// nothing to say.
typedef struct CalcLineHint {
    // "30 radians, not 30°", "π/6 degrees, not radians", or "Number by number. For vectors:"
    const char* message;
    // The line as it was most likely meant, "sin(30°)" or "dot(u, v)", and what the button that
    // writes it says, "Write 30°" or "dot(u, v)". Both are "" if there is nothing to write.
    const char* written;
    const char* write_button;
    // The same for another meaning, "cross(u, v)", or both are "".
    const char* other_written;
    const char* other_button;
    // What the button that changes the unit of the whole sheet says, "Use Degrees". "" if that
    // would not help.
    const char* use_button;
} CalcLineHint;

// Why a line has no result. The message is "" if there is nothing to say.
typedef struct CalcProblem {
    const char* message;
    bool can_wait;  // what is missing is most likely typed next, as after 2+: the message is for
                    // when the cursor has left the line
    size_t from;    // the part of the line that is wrong, in bytes, from `from` up to `to`; the
    size_t to;      // same if there is no such part
    const char* instead;  // what can be written there to put it right: "1000" for 1,000; or ""
} CalcProblem;

// What the curve of a line looks like.
typedef enum CalcCurveShape {
    CalcCurveLine,
    CalcCurveSteps,  // of y = P(X <= x), where X is a whole number: it jumps from step to step
    CalcCurveDots    // of y = 10 nCr x: only whole numbers x, to show as dots that nothing connects
} CalcCurveShape;

typedef struct CalcLine {
    CalcLineKind kind;
    const char* name;            // what the line defines, or ""
    const char* parameter;       // what stands for any number in it: "x", or the t of h(t) = t^2
    CalcProblem problem;         // also of a curve that has no value for any x, as y = 1/0
    const char* const* missing;  // names that only need a line such as a = 1
    size_t missing_count;
    // What the line finds besides `name`, for others to use: the u and a of v = u + a t with a
    // table, and the a of P(X < a) = 0.95.
    const char* const* letters;
    size_t letter_count;
    CalcTypedRow typed;          // the line as it is typed and seen, also if it cannot be read
    const CalcFormula* formula;  // the line; NULL if it cannot be read
    const CalcFormula* result;   // the value for the user; NULL if there is none to show
    const char* result_text;     // the same as plain text, or ""
    const char* const* copies;   // the result as a copy gives it: "3√2", then "4.242640687"
    size_t copy_count;           // how many texts `copies` has
    double value;  // of a number or a variable; NaN for others, and if it is not real, as 2i
    // The result of such a one with its angle: "≈ 5e^(0.927295218i)" for 3 + 4i. NULL if there is
    // none, or if the line has it already.
    const CalcRow* polar;
    bool has_curve;
    bool adjustable;  // a = 3: a slider can change it
    // a = 3 and a = pi/6: so can a slider that goes in steps of pi/6. Or `points` that no other
    // line can move, as (2, 3) and w = 3 + 4i.
    bool constant;
    bool decimal;  // the line uses a number such as 2.5: its values are only decimals
    // An equation: the rows that it shows instead of `result`, its solutions, sorted, and what it
    // solves for: "x", another name, or "" if it has no unknown and the row says whether it is
    // true. A list has rows too: its numbers, "[1/3, 2/3]" and "≈ [0.3333333333, 0.6666666667]".
    const CalcRow* rows;
    size_t row_count;
    // How many of the last rows are one solution of 2x + y = 5, x - y = 1, with a { before them:
    // x = 2 and y = 1. 0 if each row is something for itself.
    size_t joined_row_count;
    const CalcSolution* solutions;
    size_t solution_count;
    const char* unknown;
    // What the button says that adds the solutions that are not real to `rows`, "Show 2 Complex
    // Solutions", or takes them away: see CalcLineChoice. "" if there is nothing to choose.
    const char* complex_button;
    // The points that the line is, which can have `rows` too: "(2, 4)" for (a, a^2). If there is a
    // problem with one, as in (1, 2), (3, those before it. For w = 3 + 4i it is (3, 4), and for an
    // equation about z its solutions.
    const CalcPoint* points;
    size_t point_count;
    const CalcIntegral* integral;          // NULL if the line is not just an integral
    const CalcFit* fit;                    // NULL if the line fits nothing
    const CalcDistribution* distribution;  // of X ~ N(100, 15); NULL for other lines
    const CalcProbability* probability;    // NULL if the line is not just a P( )
    const CalcStatistics* statistics;      // of stats(v); NULL for other lines, as the next two
    const CalcHistogram* histogram;
    const CalcBoxPlot* box_plot;
    CalcNote note;
    // A line that this one needs, as P(X < 3) without a line for X: "X ~ N(0, 1)". Or "".
    const char* added;
    // The line of the y in y', y(2) or ∫(y, 0, 1), such as y = x^2: `uses_y` is true, and `y_line`
    // is that line.
    bool uses_y;
    size_t y_line;
    const char* curve_name;  // "f" for f(x) = x^2, "f'", "y'"; "" for a curve without a name
    CalcLineHint hint;
    // The curve, a side of the equation or what the integral integrates has sin, cos or tan of
    // something that changes with x: in degrees, that can only be seen from −360 to 360.
    bool wave;
    CalcCurveShape shape;  // of the curve, if there is one
} CalcLine;

CalcLine calc_sheet_line(const CalcSheet* sheet, size_t line);

// What a line gives to other programs (step 24). All of it is valid until the next call of the same
// function with this sheet.
//
// The result as text. The first is what ⌘C gives: the last number that is seen, "4.34932945", or
// those of all solutions, "-1.414213562, 1.414213562". Then what else there is of it: "√681/6".
// None for a line without a result. With `row` the same for one of its rows, and with
// calc_all_rows for the whole line.
#define calc_all_rows ((size_t)-1)
const char* const* calc_sheet_copied_texts(CalcSheet* sheet, size_t line, size_t row,
                                           size_t* count);
// The text with its decimals rounded to 0, 1, 2, 3 and 4 places; if all of them are below 1, the
// places count from the first digit that is not 0. None if it has no decimals.
const char* const* calc_sheet_rounded_texts(CalcSheet* sheet, const char* text, size_t* count);
// The line as it is seen, with its result, for a picture, as LaTeX, and as the MathML that Word
// turns into an equation. The formula is NULL if the line is not finished.
typedef struct CalcWholeLine {
    const CalcFormula* formula;
    const char* latex;
    const char* mathml;
} CalcWholeLine;
CalcWholeLine calc_sheet_whole_line(CalcSheet* sheet, size_t line);

// The small window of the app has a sheet of its own (step 24). calc_sheet_borrow() looks for the
// names that its lines miss in `from`, the sheet in the large window. calc_sheet_borrowed() says
// which lines to put in then, so that line `line` has them: "v0 = 12" and "h(t) = v0 t" for h(2).
// None for most lines. They go above line `place`: that is the line itself, or one further up if an
// Ans would become the result of one of them otherwise. Valid until calc_sheet_borrow() is called
// again with this sheet.
void calc_sheet_borrow(CalcSheet* sheet, CalcSheet* from);
const char* const* calc_sheet_borrowed(const CalcSheet* sheet, size_t line, size_t* count,
                                       size_t* place);

// What to type on a line below line `line` for the derivative of its curve: "f'(x)", "y'" or
// "(x^2)'"; and in an integral for the curve itself: "f(x)", "y" or "x^2". "" if there is none, or
// if it has steps or dots. The text is valid until the next call of one of the two with this sheet.
const char* calc_sheet_derivative_text(CalcSheet* sheet, size_t line);
const char* calc_sheet_integrand_text(CalcSheet* sheet, size_t line);

// What to type below X ~ N(100, 15) for a first probability: "P(85 < X < 115)". "" for other lines.
// Valid as those above.
const char* calc_sheet_probability_text(CalcSheet* sheet, size_t line);

// What to type for the statistics of a column of a table: "stats(v)", or "stats(v, f)" if a column
// f, freq or frequency says how often each number is there. "" for a column with words. And for
// those of a list, below its line: "stats(L)"; "" for other lines. Valid as those above.
const char* calc_sheet_statistics_text(CalcSheet* sheet, size_t table, size_t column);
const char* calc_sheet_list_statistics_text(CalcSheet* sheet, size_t line);
// What to type below stats(v) for a picture of the numbers: "histogram(v, 5)", with bars of a good
// width, and "boxplot(v)"; "" for other lines. Valid as those above.
const char* calc_sheet_histogram_text(CalcSheet* sheet, size_t line);
const char* calc_sheet_box_plot_text(CalcSheet* sheet, size_t line);
// The range of a bar of a histogram: "5 ≤ v < 10". Valid as those above.
const char* calc_sheet_bar_text(CalcSheet* sheet, size_t line, size_t bar);

// The headings of a table with the values of the curve of line `line`: "x" and "f(x)", "t" and
// "f(t)" for f(t) = t^2, "x" and "y(x)" for y = x^2; and for X ~ B(10, 1/4) "x", "P(X=x)" and
// "P(X<=x)", with the steps of x from "0" to "10". Those that are not there are "". Valid until the
// next call of this with the same sheet.
typedef struct CalcTableHeadings {
    const char* x;
    const char* curve;
    const char* second;
    const char* from;  // "" if the graph says where the table begins and ends
    const char* to;
    const char* step;
} CalcTableHeadings;
CalcTableHeadings calc_sheet_table_headings(CalcSheet* sheet, size_t line);

// The distributions, for a list to choose from. Always the same.
typedef struct CalcDistributionName {
    CalcDistributionKind kind;
    const char* name;            // as it is typed: "N", "chi2"
    const char* shown;           // "N(μ, σ)", "χ²(ν)"
    const char* title;           // "Normal"
    const char* about;           // when to use it: "heights, errors"
    const CalcFormula* formula;  // X ~ N(μ, σ)
    CalcDistribution start;      // what a click adds: N(0, 1)
} CalcDistributionName;
const CalcDistributionName* calc_distribution_names(size_t* count);
// The two lines that a click adds: "X ~ N(0, 1)" and "P(-1 < X < 1)", with another letter if X
// means something already. Valid until the next call of this with the same sheet.
typedef struct CalcRandomTexts {
    const char* variable;
    const char* probability;
} CalcRandomTexts;
CalcRandomTexts calc_sheet_random_texts(CalcSheet* sheet, CalcDistributionKind kind);
// A name for a new matrix: "A", or the next letter that means nothing yet. Valid until the next
// call of this with the same sheet.
const char* calc_sheet_matrix_name(CalcSheet* sheet);

// Lines that fit a formula to a column of a table, for a list to choose from: first the straight
// line "v = m t + b", then others. Their letters are those that no line uses. None for the first
// column, and for one such as f(x). Valid until the next call of this with the same sheet.
const char* const* calc_sheet_fit_texts(CalcSheet* sheet, size_t table, size_t column,
                                        size_t* count);

// Whether a line has sin, asin or another function of angles, or a °: then the user should see
// whether angles are in radians or in degrees.
bool calc_sheet_uses_angles(const CalcSheet* sheet);

// The curve of the line at one x. NaN if it has no value there, or if the line has no curve.
double calc_sheet_value(const CalcSheet* sheet, size_t line, double x);

// The slope of that curve at one x, from its derivative. NaN if it has none there, as |x| at 0.
double calc_sheet_slope(const CalcSheet* sheet, size_t line, double x);

// The curve of the line from x = `from` to x = `to`, as points to connect with straight lines. NaN
// for y ends a piece. `count` points are at equal distances, at least 2, and more are added where
// the curve ends or jumps. Changes of y below `smallest_jump` are not looked at closely. If the
// curve has dots, there are at most `count` points, one for each whole number x if they are not
// too many. The points are valid until the next call with this sheet.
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

// ---- Tables ----

typedef enum CalcColumnKind {
    CalcColumnTyped,
    CalcColumnSteps,       // from … to … step …
    CalcColumnCalculated,  // f(x), or p = 1/u
    CalcColumnWords        // typed, but nothing in it is a number
} CalcColumnKind;

typedef struct CalcColumn {
    CalcColumnKind kind;
    const char* heading;         // as it should be kept: with a name, if it had none
    const char* name;            // what formulas call it, or "" for f(x)
    const CalcFormula* formula;  // what is at its top: the name, f(x) or p = 1/u
    const char* note;            // beside it in gray: "(m/s)", or ""
    const char* problem;         // why it has no values, or ""
    const char* const* missing;  // names in it that only need a line such as a = 1
    size_t missing_count;
    bool plotted;  // whether the graph shows it as points if nobody says something else
    bool counts;   // it is called f, freq or frequency: how often the other numbers are there
    // f(x): `has_curve` is true, and `curve` is the line of the sheet whose curve has its values.
    bool has_curve;
    size_t curve;
} CalcColumn;

typedef struct CalcTableResult {
    size_t line;
    size_t rows;
    const CalcColumn* columns;
    size_t column_count;
} CalcTableResult;

// Table `table` of those that the sheet was made with. The column and the row must be there.
CalcTableResult calc_sheet_table(const CalcSheet* sheet, size_t table);

// The numbers of a column, one for each row: NaN where there is none.
const double* calc_sheet_column_values(const CalcSheet* sheet, size_t table, size_t column);

// How much room the numbers of a column need: the most characters that a cell has before the place
// where the decimal points are one below the other, and behind it; see CalcCell.
typedef struct CalcExtent {
    size_t before;
    size_t behind;
} CalcExtent;
CalcExtent calc_sheet_column_extent(const CalcSheet* sheet, size_t table, size_t column);

typedef enum CalcCellKind {
    CalcCellEmpty,
    CalcCellNumber,
    CalcCellNoValue,  // the formula of the column has no value there: "—"
    CalcCellWrong,    // what is typed is no number
    CalcCellWord      // a word that says itself that it is no number: Mars, n/a
} CalcCellKind;

typedef struct CalcCell {
    CalcCellKind kind;
    double value;      // NaN if there is none
    const char* text;  // "0.8660254", "−2", "π/6"
    size_t behind;     // the characters of it from its decimal point on: 8, 0 and 0
} CalcCell;
// The text is valid until the next call of this with the same sheet.
CalcCell calc_sheet_cell(CalcSheet* sheet, size_t table, size_t column, size_t row);

// What is shown below a table for the cell that is chosen: "f(π/3) = √3/2 ≈ 0.8660254038", or why
// it has no value. All of it is empty for a number that is typed.
typedef struct CalcCellDetail {
    const CalcFormula* formula;  // or NULL
    const char* text;            // the same as plain text
    const char* const* copies;   // the result as a copy gives it: "√3/2", then "0.8660254038"
    size_t copy_count;
    const char* problem;  // why there is no value
    const char* instead;  // what can be written into the cell to put it right, or ""
} CalcCellDetail;
// Valid until the next call of this with the same sheet.
CalcCellDetail calc_sheet_cell_detail(CalcSheet* sheet, size_t table, size_t column, size_t row);

// A cell as a copy gives it to a spreadsheet: "0.8660254038", or "". What to edit in it: "pi/6",
// or "" in a calculated column. And what to type into the first column of the next row if it goes
// on as the last rows do, or "". Valid until the next call of one of the three with the same sheet.
const char* calc_sheet_copied_cell(CalcSheet* sheet, size_t table, size_t column, size_t row);
const char* calc_sheet_cell_input(CalcSheet* sheet, size_t table, size_t column, size_t row);
const char* calc_sheet_next_row(CalcSheet* sheet, size_t table);
// The name of an axis of the graph, such as "t (s)", "v_0 [m/s]" or "Height (m)", as it is set.
// Valid until the next call of this with the same sheet.
const CalcFormula* calc_sheet_axis_name(CalcSheet* sheet, const char* text);
// The heading of a column for a table in a text: "t (s)", "v²", "P(X ≤ x)". Valid as those above.
const char* calc_sheet_shown_heading(CalcSheet* sheet, size_t table, size_t column);
// `cells` are those of one column with a line break after each but the last. They come back with
// `places` decimals, or with as many as the longest of them has. Valid as those above.
const char* calc_sheet_rounded_cells(CalcSheet* sheet, const char* cells, size_t places);

// Of the numbers in the cells from one corner of a block to the other: how many there are, their
// sum and their mean. Nothing if there are none. Valid until the next call with the same sheet.
CalcStatistics calc_sheet_cells_summary(CalcSheet* sheet, size_t table, size_t from_column,
                                        size_t to_column, size_t from_row, size_t to_row);

typedef struct CalcNewHeading {
    const char* text;
    bool typed;   // the column has cells, or steps
    bool is_new;  // this heading was just typed, so it is the one that gets another name if two
                  // columns have the same
} CalcNewHeading;
// The headings of a table as they should be kept: x and y for columns without one, T1 and T2 for
// two columns T. As many texts as headings, valid until the next call with the same sheet.
const char* const* calc_sheet_proper_headings(CalcSheet* sheet, const CalcNewHeading* headings,
                                              size_t count);

// What was copied from a spreadsheet, a web page or a file, as columns for calc_table_create().
typedef struct CalcPasted {
    const CalcTypedColumn* columns;
    size_t column_count;
    size_t rows_left_out;  // after the most rows that a table can have
} CalcPasted;
// A new table, or NULL if the text is none: it needs two rows and two columns, most of them
// numbers, or one column with at least three numbers and nothing else.
const CalcPasted* calc_pasted_table(const char* text);
// The cells to paste into a table that is there, from the chosen one on: at least one.
const CalcPasted* calc_pasted_cells(const char* text);
void calc_pasted_destroy(const CalcPasted* pasted);

// ---- The line with the cursor ----

// It is changed key by key, by the rules of docs/07-mac-app.md, section 3, step 21. Unlike a
// CalcSheet it changes: what calc_editor_state() returns is valid until the next call with the same
// editor.
typedef struct CalcEditor CalcEditor;

// The cursor is at the end of the text.
CalcEditor* calc_editor_create(const char* text);
// The editor as it is, for Undo to go back to: what is typed then goes where it would have gone
// now. It needs calc_editor_set_names() before it is used.
CalcEditor* calc_editor_copy(const CalcEditor* editor);
void calc_editor_destroy(CalcEditor* editor);

// Tells the editor what the sheet defines, for the line that it edits: after each change, and at
// the start.
void calc_editor_set_names(CalcEditor* editor, const CalcSheet* sheet, size_t line);

typedef struct CalcEditorState {
    const char* text;
    CalcTypedRow row;
    size_t caret;  // the place of the cursor
    // The places before and behind what is selected, in one row. The same if nothing is.
    size_t selection_from;
    size_t selection_to;
    const char* selected_text;
    bool after_space;  // a space was just typed: the next letter starts a new name
    // For Undo, a number, a name and any other sign are one step each, typed or deleted: how many
    // changes of the text by calc_editor_type(), CalcEditorErase or CalcEditorEraseNext, right
    // before the last one, belong to the same step. 1 for the 2 of 12, and 2 for the n of sin.
    size_t same_step;
} CalcEditorState;
CalcEditorState calc_editor_state(CalcEditor* editor);

// Types what one key gives, such as "x", "(" or " ". False if the line is full (1000 bytes).
bool calc_editor_type(CalcEditor* editor, const char* key);
// Types a name that has a key of its own on the keypad: "x", or a function with its (, such as
// "sin(", or "∫". Unlike the letters of a word, it is always that name: after an a, it is a sin( ),
// and not asin( ). What is selected goes into its parentheses.
bool calc_editor_type_name(CalcEditor* editor, const char* name);
// Types a distribution that has a key of its own on the keypad: N( behind X ~, and X ~ N( in an
// empty line or behind an X that nothing defines. False if it means nothing where the cursor is, or
// if the line is full; then nothing has changed. The editor has line `line` of the sheet, or a new
// one if the sheet has no such line.
bool calc_editor_type_distribution(CalcEditor* editor, const CalcSheet* sheet, size_t line,
                                   CalcDistributionKind kind);
// The cursor is behind the text then, or else before it, as when the next line joins this one.
bool calc_editor_paste(CalcEditor* editor, const char* text, bool caret_behind);

// A matrix with this many empty boxes, with the cursor in the first one. If the cursor is in a
// matrix already, that gets this size, and what still has a box stays. False if the line is full.
bool calc_editor_put_matrix(CalcEditor* editor, size_t rows, size_t columns);
// How large the matrix is that the cursor is in. False if it is in none.
bool calc_editor_matrix_size(const CalcEditor* editor, size_t* rows, size_t* columns);
// Whether a number or a matrix has to come next: behind an =, a + or a (, or in an empty box.
bool calc_editor_expects_value(const CalcEditor* editor);

typedef enum CalcEditorCommand {
    CalcEditorErase,      // ⌫
    CalcEditorEraseNext,  // ⌦
    CalcEditorLeft,       // ←
    CalcEditorRight,
    CalcEditorLeftItem,  // ⌥←, over a whole name, number or fraction
    CalcEditorRightItem,
    CalcEditorStart,  // ⌘←
    CalcEditorEnd,
    CalcEditorSelectLeft,  // the same with ⇧
    CalcEditorSelectRight,
    CalcEditorSelectLeftItem,
    CalcEditorSelectRightItem,
    CalcEditorSelectToStart,
    CalcEditorSelectToEnd,
    CalcEditorSelectAll,
    CalcEditorNextBox,  // Tab, also from one end of an integral to the other, from one number of
                        // N(100, 15) or P(85 < X < 115) to the next, and through a matrix
    CalcEditorPreviousBox,
    CalcEditorSelectLowerEnd,     // of the first integral in the line
    CalcEditorSelectFirstNumber,  // of the distributions and P( ) in the line
    CalcEditorSelectLastNumber,
    CalcEditorFinish  // the cursor leaves the line: what is still open is closed
} CalcEditorCommand;

// False if there is nothing to do: at the start or the end of the line, or without an empty box.
bool calc_editor_do(CalcEditor* editor, CalcEditorCommand command);

// With the mouse: `place` is a number as in CalcTypedItem.
void calc_editor_put_caret(CalcEditor* editor, size_t place);
void calc_editor_select(CalcEditor* editor, size_t from, size_t to);
void calc_editor_select_item(CalcEditor* editor, size_t place);  // the name behind the place

// For Return: the texts before and behind the cursor, valid until the next call with the same
// editor. False if the cursor is inside of something, such as a fraction, which stays in one piece.
bool calc_editor_split(CalcEditor* editor, const char** before, const char** behind);

// A name that the letters before the cursor can become: for "ra" the radius of another line, and
// for "sq" the square root.
typedef struct CalcCompletion {
    const char* name;    // "radius", "√"
    const char* detail;  // beside it: "3.7", "x^2-2", "Square root"; "" if there is nothing to say
    bool is_defined;     // by a line of the sheet, `line`
    size_t line;
} CalcCompletion;

typedef struct CalcCompletions {
    const CalcCompletion* names;
    size_t count;  // at most 5; 0 if the letters mean something already
    size_t start;  // the place where the letters begin
} CalcCompletions;

// For line `line` of the sheet, which the editor has the names of. Valid until the next call with
// the same editor.
CalcCompletions calc_editor_completions(CalcEditor* editor, const CalcSheet* sheet, size_t line);
// Types one of these names, as long as nothing has changed since. False if the line is full.
bool calc_editor_complete(CalcEditor* editor, size_t name);

// For ↑ and ↓: the first place of the row above or below the cursor, such as the denominator below
// a numerator, or the next equation of a system. False if there is none.
bool calc_editor_row_beside(const CalcEditor* editor, bool above, size_t* place);

// A name that every sheet knows, for the list of functions on the keypad. Without those of a TI-84
// for distributions, such as normalcdf: the keypad has X ~ N( ) for these. The texts are always
// valid.
typedef struct CalcKnownName {
    const char* typed;       // "sin", "sqrt", "nCr"
    const char* detail;      // "Sine", "Square root"
    bool takes_parentheses;  // sin(x), but not √x, 30° or Ans
} CalcKnownName;
size_t calc_known_name_count(void);
CalcKnownName calc_known_name(size_t i);

// ---- Numbers ----

// The text for a coordinate of a point that the graph marks, if it should be exact, such as "√3",
// "1/3" or "−π/2" (docs/07-mac-app.md, section 3, step 20). False if the graph should write it as a
// decimal: if there is no exact number, or if it is a decimal of at most 6 digits, such as 1.5.
// Only for lines that are not `decimal`. `text` gets at most `size` bytes, with a 0 at the end.
bool calc_exact_label(double value, char* text, size_t size);

// The number as it can be typed into a line, if it is exact: "sqrt(3)", "pi/2", "-1/3", "2". The
// end of an integral that is dragged onto a zero such as √3 becomes this. False if there is none;
// `text` gets at most `size` bytes, with a 0 at the end.
bool calc_exact_input(double value, char* text, size_t size);

// The number that is `k` steps of `step` after `from`, as it can be typed into a line: "0.3" for 3
// steps of 0.1 after 0, "pi/2" for 3 of pi/6. Always a decimal if `decimal`: "0.5" and not "1/2".
// `text` gets at most `size` bytes, with a 0 at the end; false if that is not enough.
bool calc_step_text(double from, double step, double k, bool decimal, char* text, size_t size);

#ifdef __cplusplus
}
#endif

#endif
