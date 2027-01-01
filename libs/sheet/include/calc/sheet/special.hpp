#pragma once

#include <cstddef>
#include <expected>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "calc/expr/trig.hpp"
#include "calc/stats/distribution.hpp"

namespace calc::sheet {

struct Expression;

// Functions that only this app has, not the terminal program (calc/expr/builtins.hpp): counting,
// as in 5! and 10 nCr 3, and those of a TI-84 for distributions, such as
// normalcdf(85, 115, 100, 15). What is asked about a random variable X, as in P(85 < X < 115), is
// calculated here too (docs/07-mac-app.md, section 3, step 23). And what a list of numbers has,
// such as its mean (lists.hpp).
enum class SpecialId {
    Factorial,
    Combinations,
    Permutations,
    // About a random variable. The numbers of its distribution are behind the parts that are typed
    // (prepare() in evaluator.hpp).
    Between,    // P(85 < X < 115), and P(X < 3), one of whose two ends is infinite
    Exactly,    // P(X = 3)
    Mean,       // E(X)
    Variance,   // Var(X)
    Deviation,  // stdev(X)
    // Functions of a TI-84, each with a distribution
    Density,     // normalpdf(x, 0, 1), binompdf(10, 1/4, 3)
    Cumulative,  // normalcdf(85, 115, 100, 15), binomcdf(10, 1/4, 3)
    Inverse,     // invNorm(0.95, 100, 15)
    // Of a complex number
    Angle,          // arg(1 + i)
    Conjugate,      // conj(3 + 4i)
    RealPart,       // re(3 + 4i)
    ImaginaryPart,  // im(3 + 4i)
    // Matrices, which without_matrices() (matrices.hpp) calculates
    Identity,     // identity(3)
    Transposed,   // transpose(A), and A^T
    Determinant,  // det(A)
    RowReduced,   // rref(A)
    // Of lists that are vectors
    Dot,    // dot(u, v)
    Cross,  // cross(u, v)
    Norm,   // norm(u), or norm(3, 4)
    // Of a list, as in mean(L), or of several numbers, as in mean(3, 5, 8)
    Sum,
    Product,
    Count,
    Average,
    Median,
    Mode,
    Least,
    Greatest,
    LowerQuartile,
    UpperQuartile,
    SampleDeviation,
    PopulationDeviation,
    SampleVariance,
    PopulationVariance,
    // All of a line: many results at once, or something to draw
    Statistics,  // stats(L)
    Histogram,   // histogram(L, 5)
    BoxPlot      // boxplot(L)
};

struct SpecialFunction {
    SpecialId id;
    std::string_view name;       // as it is typed: "nCr", "normalcdf"
    std::size_t least = 0;       // how many values it takes at least
    std::size_t most = 0;        // and at most
    std::string_view example{};  // "normalcdf(85, 115, 100, 15)"
    std::optional<stats::DistributionKind> distribution{};
};

// Those with a name that can be typed. Not E, Var and stdev, which need a random variable.
std::span<const SpecialFunction> special_functions();
// The one with this name, in any upper and lower case, or null. Some have a second name: stdDev,
// as on a TI-84, is stdev.
const SpecialFunction* find_special(std::string_view name);

// Whether it takes a list, as mean, histogram and norm do, or two, as dot does.
bool takes_list(SpecialId id);
// Whether it takes a matrix: transpose, det and rref.
bool takes_matrix(SpecialId id);
// Whether it takes a complex number: arg, conj, re and im.
bool takes_complex(SpecialId id);
// Whether it can be written without parentheses, as sin x is: det A, norm u and arg z.
bool is_written_bare(SpecialId id);
// Whether a line can give its name to a number, as in mean = 5 and re = 6.37e6: that of a function
// of lists, of complex numbers or of matrices. Q1, Q3, arg, conj, re, im and those for matrices and
// vectors can also name a function, as in Q1(t) = 5t.
bool can_be_variable(SpecialId id);
bool can_be_any_name(SpecialId id);
// Whether it is all of a line, as stats(L) is.
bool is_whole_line(SpecialId id);
// What to say to mean(5) and det(5): "mean takes a list, as in mean([3, 5, 8])".
std::string what_it_takes(const SpecialFunction& function);
// Those that take a list, and those that are typed another way: Factorial, Between, Exactly, Mean,
// Variance, Deviation. And for a distribution its Density.
const SpecialFunction& special(SpecialId id);
const SpecialFunction& density_function(stats::DistributionKind kind);

// Whether special_value() can calculate it from the values of its parts. Not mean(3, 5, 8) and
// det(A), which are calculated before that (lists.hpp, matrices.hpp): of those that take a list,
// only the larger and the smaller of two numbers are left.
bool has_special_value(const Expression& special);
// The most parts that such a Special has, with the numbers of a distribution.
inline constexpr std::size_t kMostSpecialParts = 4;

// The parts of a Special that are typed, without the numbers of the distribution of its X.
std::size_t own_parts(const Expression& special);

// What is between the parentheses of a Special that is written with some, from left to right: 85,
// <, X, ≤ and 115 for P(85 < X ≤ 115); 10, "," and 3 for nCr(10, 3). A sign is empty where there is
// a part or the X.
struct WrittenPart {
    const Expression* part = nullptr;
    std::string_view sign{};  // "," "=" "<" "≤" ">" "≥"
};
std::vector<WrittenPart> written_parts(const Expression& special);

// The distribution that a Special is about; nothing for 5! and nCr, and for an X whose distribution
// is not filled in.
std::optional<stats::DistributionKind> distribution_kind(const Expression& special);

// Whether it is the smaller or the larger one of two numbers, as max(x, 2) is.
bool is_min_or_max(const Expression& special);
// The same with |x|: (u + v + |u - v|)/2 for max(u, v), and a minus there for min(u, v). It has the
// same corners, but not always the same last digit.
std::shared_ptr<const Expression> with_absolute_value(const Expression& min_or_max);

// Whether it asks about a random variable, as P(85 < X < 115) and E(X) do.
bool is_about_random(const Expression& special);
// Whether it is a P( ), as P(85 < X < 115) and P(X = 3) are.
bool is_probability(const Expression& special);

// Which parts of a Special that has to do with a distribution are the numbers of that: from `first`
// on, 0, 1 or 2 of them.
struct NumberParts {
    std::size_t first = 0;
    std::size_t count = 0;
};
NumberParts number_parts(const Expression& special);

// The distribution that a Special is about, if its parts have these values. An error if there is
// none with such numbers: 0 if the first one cannot be, or 1.
std::expected<stats::Distribution, std::size_t> distribution_of(const Expression& special,
                                                                std::span<const double> values);
// Of a P( ) whose parts have these values. Nothing if there is no such distribution.
std::optional<stats::Parts> probability_of(const Expression& special,
                                           std::span<const double> values);

// The value of a Special whose parts have these values, each finite, but for the ends of a P( ).
// Nothing if there is none.
std::optional<double> special_value(const Expression& special, std::span<const double> values,
                                    expr::AngleMode angle_mode);

// Why there is none, and which of its parts is to blame; as many as it has if that is all of it.
struct SpecialReason {
    std::string message{};
    std::size_t part = 0;
};
SpecialReason why_no_special_value(const Expression& special, std::span<const double> values);

// Why it has no derivative that can be calculated: "nCr is only for whole numbers, so …".
std::string why_no_derivative(const Expression& special);

// A number that this part can be, whatever the others are, unless they are wrong themselves.
Expression good_number(const Expression& special, std::size_t part);

// What the graph of an expression looks like, whose names and functions are filled in.
enum class CurveShape {
    Line,
    Steps,  // P(X <= x), where X is always a whole number: it jumps from one step to the next
    Dots    // 10 nCr x and P(X = x): it has a value only for whole numbers x, or else is 0
};
CurveShape shape_of(const Expression& prepared);

// Why there is no such distribution: "The standard deviation has to be greater than 0".
std::string_view why_no_distribution(stats::DistributionKind kind, std::size_t number);

// N, B, Geo and so on, as they are written after X ~, or as others write them, such as Bin. Names
// of two letters or more in any upper and lower case. Null if it is none.
struct DistributionName {
    std::string_view name;  // "N", "chi2"
    stats::DistributionKind kind;
    std::string_view example;  // "N(100, 15)"
    std::string_view title;    // "Normal"
    std::string_view shown;    // "N(μ, σ)", "χ²(ν)"
    std::string_view about;    // when to use it: "heights, errors"
    std::string_view start;    // what a new line begins with: "N(0, 1)"
};
std::span<const DistributionName> distribution_names();  // one for each distribution
const DistributionName* find_distribution(std::string_view name);
const DistributionName& name_of(stats::DistributionKind kind);

}  // namespace calc::sheet
