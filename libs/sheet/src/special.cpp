#include "calc/sheet/special.hpp"

#include <algorithm>
#include <cmath>
#include <format>
#include <limits>
#include <utility>

#include "calc/expr/wide.hpp"
#include "calc/sheet/expression.hpp"
#include "names.hpp"

namespace calc::sheet {
namespace {

using expr::Wide;
using stats::Distribution;
using enum stats::DistributionKind;

constexpr std::size_t kAny = 1000;  // more than a line has room for

constexpr SpecialFunction kTyped[] = {
    {SpecialId::Combinations, "nCr", 2, 2, "nCr(10, 3)"},
    {SpecialId::Permutations, "nPr", 2, 2, "nPr(10, 3)"},
    {SpecialId::Density, "normalpdf", 1, 3, "normalpdf(110, 100, 15)", Normal},
    {SpecialId::Cumulative, "normalcdf", 2, 4, "normalcdf(85, 115, 100, 15)", Normal},
    {SpecialId::Inverse, "invNorm", 1, 3, "invNorm(0.95, 100, 15)", Normal},
    {SpecialId::Density, "binompdf", 3, 3, "binompdf(10, 1/4, 3)", Binomial},
    {SpecialId::Cumulative, "binomcdf", 3, 3, "binomcdf(10, 1/4, 3)", Binomial},
    {SpecialId::Inverse, "invBinom", 3, 3, "invBinom(0.9, 10, 1/4)", Binomial},
    {SpecialId::Density, "geometpdf", 2, 2, "geometpdf(1/6, 3)", Geometric},
    {SpecialId::Cumulative, "geometcdf", 2, 2, "geometcdf(1/6, 3)", Geometric},
    {SpecialId::Density, "poissonpdf", 2, 2, "poissonpdf(4, 3)", Poisson},
    {SpecialId::Cumulative, "poissoncdf", 2, 2, "poissoncdf(4, 3)", Poisson},
    {SpecialId::Density, "tpdf", 2, 2, "tpdf(1.5, 9)", Student},
    {SpecialId::Cumulative, "tcdf", 3, 3, "tcdf(-2, 2, 9)", Student},
    {SpecialId::Inverse, "invT", 2, 2, "invT(0.975, 9)", Student},
    {SpecialId::Density, "chi2pdf", 2, 2, "chi2pdf(5, 3)", ChiSquared},
    {SpecialId::Cumulative, "chi2cdf", 3, 3, "chi2cdf(0, 5, 3)", ChiSquared},
    {SpecialId::Inverse, "invChi2", 2, 2, "invChi2(0.95, 3)", ChiSquared},
    {SpecialId::Density, "Fpdf", 3, 3, "Fpdf(2, 3, 12)", Fisher},
    {SpecialId::Cumulative, "Fcdf", 4, 4, "Fcdf(0, 2, 3, 12)", Fisher},
    {SpecialId::Inverse, "invF", 3, 3, "invF(0.95, 3, 12)", Fisher},
    // Not on a TI-84: these two are easy to calculate, but the slope of P(X < x) needs a name.
    {SpecialId::Density, "uniformpdf", 3, 3, "uniformpdf(3, 2, 6)", Uniform},
    {SpecialId::Density, "exponpdf", 2, 2, "exponpdf(3, 1/2)", Exponential},
    // Of a complex number
    {SpecialId::Angle, "arg", 1, 1, "arg(1 + i)"},
    {SpecialId::Conjugate, "conj", 1, 1, "conj(3 + 4i)"},
    {SpecialId::RealPart, "re", 1, 1, "re(3 + 4i)"},
    {SpecialId::ImaginaryPart, "im", 1, 1, "im(3 + 4i)"},
    // Matrices and vectors
    {SpecialId::Identity, "identity", 1, 1, "identity(3)"},
    {SpecialId::Transposed, "transpose", 1, 1, "transpose([2, 1; 1, −1])"},
    {SpecialId::Determinant, "det", 1, 1, "det([2, 1; 1, −1])"},
    {SpecialId::RowReduced, "rref", 1, 1, "rref([2, 1, 5; 1, −1, 1])"},
    {SpecialId::Dot, "dot", 2, 2, "dot([1, 2], [3, 4])"},
    {SpecialId::Cross, "cross", 2, 2, "cross([1, 2, 3], [4, 5, 6])"},
    {SpecialId::Norm, "norm", 1, kAny, "norm([3, 4])"},
    // Of a list
    {SpecialId::Sum, "sum", 1, kAny, "sum([3, 5, 8])"},
    {SpecialId::Product, "prod", 1, kAny, "prod([3, 5, 8])"},
    {SpecialId::Count, "count", 1, kAny, "count([3, 5, 8])"},
    {SpecialId::Average, "mean", 1, kAny, "mean([3, 5, 8])"},
    {SpecialId::Median, "median", 1, kAny, "median([3, 5, 8])"},
    {SpecialId::Mode, "mode", 1, kAny, "mode([3, 5, 5, 8])"},
    {SpecialId::Least, "min", 1, kAny, "min([3, 5, 8])"},
    {SpecialId::Greatest, "max", 1, kAny, "max([3, 5, 8])"},
    {SpecialId::LowerQuartile, "Q1", 1, kAny, "Q1([3, 5, 8])"},
    {SpecialId::UpperQuartile, "Q3", 1, kAny, "Q3([3, 5, 8])"},
    {SpecialId::SampleDeviation, "stdev", 1, kAny, "stdev([3, 5, 8])"},
    {SpecialId::PopulationDeviation, "stdevp", 1, kAny, "stdevp([3, 5, 8])"},
    {SpecialId::SampleVariance, "var", 1, kAny, "var([3, 5, 8])"},
    {SpecialId::PopulationVariance, "varp", 1, kAny, "varp([3, 5, 8])"},
    {SpecialId::Statistics, "stats", 1, kAny, "stats([3, 5, 8])"},
    {SpecialId::Histogram, "histogram", 1, 3, "histogram([3, 5, 8], 2)"},
    {SpecialId::BoxPlot, "boxplot", 1, kAny, "boxplot([3, 5, 8])"},
};

// What others call them: the names of a TI-84, and those of spreadsheets
constexpr std::pair<std::string_view, std::string_view> kSecondNames[] = {
    {"stdDev", "stdev"}, {"stddev", "stdev"}, {"std", "stdev"},      {"SD", "stdev"},
    {"sd", "stdev"},     {"variance", "var"}, {"average", "mean"},   {"avg", "mean"},
    {"dim", "count"},    {"product", "prod"}, {"hist", "histogram"}, {"angle", "arg"},
    {"real", "re"},      {"imag", "im"},      {"conjugate", "conj"}, {"determinant", "det"},
    {"eye", "identity"},
};

constexpr SpecialFunction kOthers[] = {
    {SpecialId::Factorial, "!", 1, 1, "5!"},      {SpecialId::Between, "P", 2, 2, "P(X < 3)"},
    {SpecialId::Exactly, "P", 1, 1, "P(X = 3)"},  {SpecialId::Mean, "E", 0, 0, "E(X)"},
    {SpecialId::Variance, "Var", 0, 0, "Var(X)"}, {SpecialId::Deviation, "stdev", 0, 0, "stdev(X)"},
};

constexpr DistributionName kDistributions[] = {
    {"N", Normal, "N(100, 15)", "Normal", "N(μ, σ)", "heights, errors", "N(0, 1)"},
    {"B", Binomial, "B(10, 1/4)", "Binomial", "B(n, p)", "successes in n tries", "B(10, 1/2)"},
    {"Geo", Geometric, "Geo(1/6)", "Geometric", "Geo(p)", "tries up to the first success",
     "Geo(1/6)"},
    {"Po", Poisson, "Po(4)", "Poisson", "Po(λ)", "events in a given time", "Po(4)"},
    {"t", Student, "t(9)", "Student’s t", "t(ν)", "means of small samples", "t(9)"},
    {"chi2", ChiSquared, "chi2(3)", "Chi-squared", "χ²(ν)", "tests of counts", "chi2(3)"},
    {"F", Fisher, "F(3, 12)", "F", "F(d₁, d₂)", "comparing variances", "F(3, 12)"},
    {"U", Uniform, "U(2, 6)", "Uniform", "U(a, b)", "all equally likely", "U(0, 1)"},
    {"Exp", Exponential, "Exp(1/2)", "Exponential", "Exp(λ)", "waiting times", "Exp(1)"},
};
// As others write them
constexpr std::pair<std::string_view, stats::DistributionKind> kOtherNames[] = {
    {"Norm", Normal},     {"Normal", Normal},     {"Bin", Binomial},
    {"Binom", Binomial},  {"Binomial", Binomial}, {"Bi", Binomial},
    {"G", Geometric},     {"Geom", Geometric},    {"Geometric", Geometric},
    {"P", Poisson},       {"Poi", Poisson},       {"Pois", Poisson},
    {"Poisson", Poisson}, {"T", Student},         {"Student", Student},
    {"χ2", ChiSquared},   {"Chi2", ChiSquared},   {"chisq", ChiSquared},
    {"Unif", Uniform},    {"Uniform", Uniform},   {"Exponential", Exponential},
};

// ---- Counting ----

// A whole number from 0 on, but for rounding: 0.1 · 3 · 10 is 3.
std::optional<double> counted(double value) {
    const double whole = std::round(value);
    if (std::fabs(value - whole) > 1e-12 * std::max(1.0, std::fabs(value))) return std::nullopt;
    return whole >= 0 ? std::optional(whole) : std::nullopt;
}

std::optional<double> finite(double value) {
    return std::isfinite(value) ? std::optional(value) : std::nullopt;
}

// n · (n - 1) · …, k numbers in all
std::optional<double> permutations(double n, double k) {
    if (k > n) return 0;
    Wide product{1};
    for (double i = 0; i < k; ++i) {
        product = product * expr::sum_of(n, -i);
        if (!std::isfinite(product.high)) return std::nullopt;
    }
    return product.high;
}

std::optional<double> combinations(double n, double k) {
    if (k > n) return 0;
    k = std::min(k, n - k);
    Wide product{1};
    for (double i = 1; i <= k; ++i) {
        product = product / Wide{i} * expr::sum_of(n - k, i);
        if (!std::isfinite(product.high)) return std::nullopt;
    }
    return product.high;
}

// ---- Distributions ----

stats::DistributionKind kind_of(const Expression& e) {
    return is_about_random(e) ? e.distribution : *e.special->distribution;
}

}  // namespace

std::span<const SpecialFunction> special_functions() { return kTyped; }

bool takes_list(SpecialId id) { return id >= SpecialId::Dot; }
bool takes_matrix(SpecialId id) {
    return id >= SpecialId::Transposed && id <= SpecialId::RowReduced;
}
bool takes_complex(SpecialId id) {
    return id >= SpecialId::Angle && id <= SpecialId::ImaginaryPart;
}
bool is_written_bare(SpecialId id) {
    return takes_matrix(id) || id == SpecialId::Norm || id == SpecialId::Angle;
}
bool can_be_variable(SpecialId id) { return id >= SpecialId::Angle; }
bool can_be_any_name(SpecialId id) {
    return id == SpecialId::LowerQuartile || id == SpecialId::UpperQuartile ||
           (id >= SpecialId::Angle && id <= SpecialId::Norm);
}

bool is_whole_line(SpecialId id) {
    return id == SpecialId::Statistics || id == SpecialId::Histogram || id == SpecialId::BoxPlot;
}

std::string what_it_takes(const SpecialFunction& function) {
    std::string needs = "a list";
    if (function.id == SpecialId::Dot) needs = "two lists";
    if (function.id == SpecialId::Cross) needs = "two lists of 3 numbers";
    if (takes_matrix(function.id)) needs = "a matrix";
    if (!takes_list(function.id) && !takes_matrix(function.id)) {
        const std::string count = function.least == function.most
                                      ? std::to_string(function.least)
                                      : std::format("{} to {}", function.least, function.most);
        needs = std::format("{} value{}", count, function.most == 1 ? "" : "s");
    }
    return std::format("{} takes {}, as in {}", function.name, needs, function.example);
}

const SpecialFunction* find_special(std::string_view name) {
    for (const auto& [other, known] : kSecondNames) {
        if (is_same_in_any_case(other, name)) name = known;
    }
    const auto* found = std::ranges::find_if(kTyped, [name](const SpecialFunction& function) {
        return is_same_in_any_case(function.name, name);
    });
    return found == std::end(kTyped) ? nullptr : found;
}

const SpecialFunction& special(SpecialId id) {
    if (can_be_variable(id)) return *std::ranges::find(kTyped, id, &SpecialFunction::id);
    return *std::ranges::find(kOthers, id, &SpecialFunction::id);
}

const SpecialFunction& density_function(stats::DistributionKind kind) {
    return *std::ranges::find_if(kTyped, [kind](const SpecialFunction& function) {
        return function.id == SpecialId::Density && function.distribution == kind;
    });
}

bool has_special_value(const Expression& e) {
    return e.special->id < SpecialId::Identity || is_min_or_max(e);
}

bool is_min_or_max(const Expression& e) {
    return e.parts.size() == 2 &&
           (e.special->id == SpecialId::Least || e.special->id == SpecialId::Greatest);
}

ExpressionPtr with_absolute_value(const Expression& e) {
    const auto make = [&e](Expression expression) {
        expression.from = e.from;
        expression.to = e.to;
        return std::make_shared<const Expression>(std::move(expression));
    };
    const ExpressionPtr& u = e.parts[0];
    const ExpressionPtr& v = e.parts[1];
    const ExpressionPtr apart = make({.kind = Kind::Builtin,
                                      .builtin = expr::find_builtin("abs"),
                                      .parts = {make({.kind = Kind::Subtract, .parts = {u, v}})}});
    const Kind sign = e.special->id == SpecialId::Greatest ? Kind::Add : Kind::Subtract;
    return make({.kind = Kind::Divide,
                 .parts = {make({.kind = sign,
                                 .parts = {make({.kind = Kind::Add, .parts = {u, v}}), apart}}),
                           make({.value = 2, .name = "2"})}});
}

bool is_about_random(const Expression& e) {
    switch (e.special->id) {
        case SpecialId::Between:
        case SpecialId::Exactly:
        case SpecialId::Mean:
        case SpecialId::Variance:
        case SpecialId::Deviation:
            return true;
        default:
            return false;
    }
}

bool is_probability(const Expression& e) {
    return e.special->id == SpecialId::Between || e.special->id == SpecialId::Exactly;
}

std::size_t own_parts(const Expression& e) {
    switch (e.special->id) {
        case SpecialId::Between:
            return 2;
        case SpecialId::Exactly:
            return 1;
        case SpecialId::Mean:
        case SpecialId::Variance:
        case SpecialId::Deviation:
            return 0;
        default:
            return e.parts.size();
    }
}

std::vector<WrittenPart> written_parts(const Expression& e) {
    std::vector<WrittenPart> pieces;
    const std::size_t count = own_parts(e);
    if (!is_about_random(e)) {
        for (std::size_t k = 0; k < count; ++k) {
            if (k > 0) pieces.push_back({.sign = ","});
            pieces.push_back({.part = e.parts[k].get()});
        }
        return pieces;
    }
    const WrittenPart x;
    if (e.special->id == SpecialId::Exactly) return {x, {.sign = "="}, {.part = e.parts[0].get()}};
    if (count < 2) return {x};
    const auto is_there = [&e](std::size_t k) {
        return e.parts[k]->kind != Kind::Number || !std::isinf(e.parts[k]->value);
    };
    if (is_there(0) && !is_there(1)) {
        return {x, {.sign = e.with_from ? "≥" : ">"}, {.part = e.parts[0].get()}};
    }
    if (is_there(0)) {
        pieces.push_back({.part = e.parts[0].get()});
        pieces.push_back({.sign = e.with_from ? "≤" : "<"});
    }
    pieces.push_back(x);
    pieces.push_back({.sign = e.with_to ? "≤" : "<"});
    pieces.push_back({.part = e.parts[1].get()});
    return pieces;
}

std::optional<stats::DistributionKind> distribution_kind(const Expression& e) {
    if (!is_about_random(e)) return e.special->distribution;
    return e.parts.size() > own_parts(e) ? std::optional(e.distribution) : std::nullopt;
}

NumberParts number_parts(const Expression& e) {
    const stats::DistributionKind kind = kind_of(e);
    // The numbers of binompdf(10, 1/4, 3) come first, but not those of normalpdf(110, 100, 15).
    const SpecialId id = e.special->id;
    const bool in_front =
        (id == SpecialId::Density || id == SpecialId::Cumulative) && stats::is_discrete(kind);
    const std::size_t first = is_about_random(e)            ? own_parts(e)
                              : in_front                    ? 0
                              : id == SpecialId::Cumulative ? 2
                                                            : 1;
    return {first, std::min(stats::count_of_numbers(kind), e.parts.size() - first)};
}

std::expected<Distribution, std::size_t> distribution_of(const Expression& e,
                                                         std::span<const double> values) {
    const auto [first, count] = number_parts(e);
    // normalcdf(-1, 1) is about N(0, 1).
    return stats::make_distribution(kind_of(e), count > 0 ? values[first] : 0,
                                    count > 1 ? values[first + 1] : 1);
}

std::optional<stats::Parts> probability_of(const Expression& e, std::span<const double> values) {
    const auto d = distribution_of(e, values);
    if (!d) return std::nullopt;
    if (e.special->id == SpecialId::Between) {
        return stats::probability(*d, {values[0], values[1], e.with_from, e.with_to});
    }
    if (!stats::is_discrete(d->kind)) return stats::Parts{};
    return stats::probability(*d, {values[0], values[0]});
}

std::optional<double> special_value(const Expression& e, std::span<const double> values,
                                    expr::AngleMode angle_mode) {
    const SpecialId id = e.special->id;
    if (id == SpecialId::Angle) {  // of a real number: 0 or half a turn
        if (values[0] == 0) return std::nullopt;
        return values[0] > 0 ? 0 : 2 * expr::arcsine(1, angle_mode);
    }
    if (id == SpecialId::ImaginaryPart) return 0;
    if (takes_complex(id)) return values[0];
    if (id == SpecialId::Least) return std::min(values[0], values[1]);
    if (id == SpecialId::Greatest) return std::max(values[0], values[1]);
    if (id == SpecialId::Factorial) {
        const auto n = counted(values[0]);
        return n ? permutations(*n, *n) : std::nullopt;
    }
    if (id == SpecialId::Combinations || id == SpecialId::Permutations) {
        const auto n = counted(values[0]);
        const auto k = counted(values[1]);
        if (!n || !k) return std::nullopt;
        return id == SpecialId::Combinations ? combinations(*n, *k) : permutations(*n, *k);
    }
    const auto made = distribution_of(e, values);
    if (!made) return std::nullopt;
    const Distribution& d = *made;
    const bool discrete = stats::is_discrete(d.kind);
    switch (id) {
        case SpecialId::Between:
        case SpecialId::Exactly:
            return probability_of(e, values)->inside;
        case SpecialId::Mean:
            return stats::mean(d);
        case SpecialId::Variance:
            return stats::variance(d);
        case SpecialId::Deviation:
            return stats::variance(d).transform([](double v) { return std::sqrt(v); });
        case SpecialId::Density:
            return finite(stats::density(d, discrete ? values.back() : values[0]));
        case SpecialId::Cumulative:
            if (discrete) return stats::up_to(d, values.back()).inside;
            // From 115 to 85 it is less than 0, as an integral is.
            return values[0] <= values[1] ? stats::probability(d, {values[0], values[1]}).inside
                                          : -stats::probability(d, {values[1], values[0]}).inside;
        default:  // Inverse
            if (!(values[0] >= 0 && values[0] <= 1)) return std::nullopt;
            return finite(stats::quantile(d, values[0], 1 - values[0]));
    }
}

SpecialReason why_no_special_value(const Expression& e, std::span<const double> values) {
    constexpr std::string_view kTooLarge = "This is too large. Numbers go up to about 1.8·10^308";
    const std::string_view name = e.special->name;
    const std::size_t all = e.parts.size();
    switch (e.special->id) {
        case SpecialId::Angle:
            return {"0 has no angle", 0};
        case SpecialId::Factorial:
            if (counted(values[0])) {
                return {"Factorials go up to 170!, because numbers go up to about 1.8·10^308", all};
            }
            return {"A factorial needs a whole number from 0 on", 0};
        case SpecialId::Combinations:
        case SpecialId::Permutations:
            for (const std::size_t part : {0U, 1U}) {
                if (counted(values[part])) continue;
                return {std::format("{} needs whole numbers from 0 on, as in {}", name,
                                    e.special->example),
                        part};
            }
            return {std::string(kTooLarge), all};
        default:
            break;
    }
    if (const auto made = distribution_of(e, values); !made) {
        return {std::string(why_no_distribution(kind_of(e), made.error())),
                number_parts(e).first + made.error()};
    }
    const bool t = kind_of(e) == Student;
    switch (e.special->id) {
        case SpecialId::Mean:
            return {t ? "t(ν) has a mean only for ν > 1" : "F(d₁, d₂) has a mean only for d₂ > 2",
                    all};
        case SpecialId::Variance:
        case SpecialId::Deviation:
            return {t ? "t(ν) has a variance only for ν > 2"
                      : "F(d₁, d₂) has a variance only for d₂ > 4",
                    all};
        case SpecialId::Density:
            return {"The curve goes to infinity here", all};
        default:
            if (values[0] >= 0 && values[0] <= 1) {
                return {std::format("For a probability of {}, {} is infinite", values[0], name), 0};
            }
            return {std::format("{} needs a probability from 0 to 1", name), 0};
    }
}

std::string why_no_derivative(const Expression& e) {
    switch (e.special->id) {
        case SpecialId::Factorial:
            return "Factorials are only for whole numbers, so they have no derivative";
        case SpecialId::Combinations:
        case SpecialId::Permutations:
            return std::format("{} is only for whole numbers, so it has no derivative",
                               e.special->name);
        default:
            break;
    }
    const auto kind = distribution_kind(e);
    if (kind && stats::is_discrete(*kind)) {
        return "X is always a whole number here, so there is no derivative";
    }
    return "This derivative cannot be calculated yet";
}

Expression good_number(const Expression& e, std::size_t part) {
    double value = 1;
    if (e.special->id == SpecialId::Inverse && part == 0) value = 0.5;
    if (distribution_kind(e) == Uniform) {
        const std::size_t first = number_parts(e).first;
        if (part == first) value = -1e300;
        if (part == first + 1) value = 1e300;
    }
    return {.value = value, .name = "1"};
}

CurveShape shape_of(const Expression& e) {
    CurveShape shape = CurveShape::Line;
    for (const ExpressionPtr& part : e.parts) shape = std::max(shape, shape_of(*part));
    if (e.kind != Kind::Special || takes_list(e.special->id)) return shape;
    const auto kind = distribution_kind(e);
    if (kind && !stats::is_discrete(*kind)) return shape;
    const SpecialId id = e.special->id;
    const bool jumps =
        id == SpecialId::Between || id == SpecialId::Cumulative || id == SpecialId::Inverse;
    const NumberParts numbers = kind ? number_parts(e) : NumberParts{};
    for (std::size_t k = 0; k < e.parts.size(); ++k) {
        if (!uses_of(*e.parts[k]).parameter) continue;
        if (k >= numbers.first && k < numbers.first + numbers.count) {
            // The p of B(n, p) can be any number, but not the n.
            if (kind == Binomial && k == numbers.first) return CurveShape::Dots;
        } else {
            shape = std::max(shape, jumps ? CurveShape::Steps : CurveShape::Dots);
        }
    }
    return shape;
}

std::string_view why_no_distribution(stats::DistributionKind kind, std::size_t number) {
    switch (kind) {
        case Normal:
            return number == 0 ? "The mean is too large"
                               : "The standard deviation has to be greater than 0";
        case Binomial:
            return number == 0 ? "The number of tries has to be a whole number from 1 to 10^9"
                               : "The probability of a success has to be from 0 to 1";
        case Geometric:
            return "The probability of a success has to be greater than 0, and at most 1";
        case Poisson:
            return "The mean has to be greater than 0, and at most 10^9";
        case Student:
            return "The degrees of freedom have to be greater than 0";
        case ChiSquared:
        case Fisher:
            return number == 0
                       ? "The degrees of freedom have to be greater than 0, and at most 10^9"
                       : "The degrees of freedom have to be greater than 0";
        case Uniform:
            return "The second number of U(a, b) has to be greater than the first";
        case Exponential:
            return "The rate has to be greater than 0";
    }
    return "";  // not reached
}

std::span<const DistributionName> distribution_names() { return kDistributions; }

const DistributionName* find_distribution(std::string_view name) {
    const auto is_it = [name](std::string_view known) {
        return known == name || (name.size() > 1 && is_same_in_any_case(known, name));
    };
    const auto* found = std::ranges::find_if(kDistributions, is_it, &DistributionName::name);
    if (found != std::end(kDistributions)) return found;
    for (const auto& [other, kind] : kOtherNames) {
        if (is_it(other)) return &name_of(kind);
    }
    return nullptr;
}

const DistributionName& name_of(stats::DistributionKind kind) {
    return *std::ranges::find(kDistributions, kind, &DistributionName::kind);
}

}  // namespace calc::sheet
