#include "calc/sheet/derivative.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <map>
#include <numeric>
#include <utility>
#include <vector>

#include "calc/expr/builtins.hpp"
#include "calc/expr/display.hpp"
#include "calc/sheet/evaluator.hpp"
#include "calc/sheet/lists.hpp"
#include "calc/sheet/special.hpp"
#include "names.hpp"
#include "rational.hpp"

namespace calc::sheet {
namespace {

using expr::Builtin;

using namespace rational;

// above/below with a decimal point, if below has no prime factors but 2 and 5: 5/2 is "2.5".
std::optional<std::string> decimal_digits(std::int64_t above, std::int64_t below) {
    std::int64_t scale = 1;
    std::size_t places = 0;
    while (scale % below != 0) {
        if (places == 15) return std::nullopt;
        scale *= 10;
        ++places;
    }
    const auto scaled = times(above, scale / below);
    if (!scaled) return std::nullopt;
    std::string digits = std::to_string(*scaled);
    if (places == 0) return digits;
    if (digits.size() <= places) digits.insert(0, places + 1 - digits.size(), '0');
    digits.insert(digits.size() - places, ".");
    return digits;
}

const expr::BuiltinInfo* info(Builtin id) {
    for (const expr::BuiltinInfo& builtin : expr::builtins()) {
        if (builtin.id == id) return &builtin;
    }
    return nullptr;  // not reached: every Builtin has its info
}

// ---- Looking at expressions ----

std::optional<Rational> exact(const Expression& e) {
    switch (e.kind) {
        case Kind::Number:
            return exact_number(e.name, e.value);
        case Kind::Negate: {
            const auto inside = exact(*e.parts[0]);
            if (!inside) return std::nullopt;
            return negated(*inside);
        }
        case Kind::Divide: {
            const auto above = exact(*e.parts[0]);
            const auto below = exact(*e.parts[1]);
            if (!above || !below) return std::nullopt;
            return quotient(*above, *below);
        }
        default:
            return std::nullopt;
    }
}

bool is_zero(const Expression& e) {
    const auto value = exact(e);
    return value && value->above == 0;
}

// Whether the expression changes with its parameter. A call of a function f(u) changes only if u
// does: the parameter inside f is f's own.
bool depends(const Expression& e) {
    if (e.kind == Kind::Parameter) return true;
    if (e.kind == Kind::Call) return depends(*e.parts[0]);
    if (e.kind == Kind::Integral) return depends(*e.parts[1]) || depends(*e.parts[2]);
    return std::ranges::any_of(e.parts, [](const ExpressionPtr& part) { return depends(*part); });
}

bool equal(const Expression& a, const Expression& b) {
    if (&a == &b) return true;
    if (a.kind != b.kind || a.parts.size() != b.parts.size()) return false;
    switch (a.kind) {
        case Kind::Number:
        case Kind::Ans:
            if (a.value != b.value) return false;
            break;
        case Kind::Constant:
        case Kind::Builtin:
            if (a.builtin != b.builtin) return false;
            break;
        case Kind::Special:
            if (a.special != b.special || a.name != b.name || a.with_from != b.with_from ||
                a.with_to != b.with_to || a.distribution != b.distribution) {
                return false;
            }
            break;
        case Kind::Variable:
        case Kind::Parameter:
        case Kind::Call:
        case Kind::Derivative:
        case Kind::Integral:
            if (a.name != b.name) return false;
            break;
        case Kind::Column:
        case Kind::NamedList:
        case Kind::Complex:
            if (a.name != b.name || a.value != b.value || a.imaginary != b.imaginary) return false;
            break;
        default:
            break;
    }
    for (std::size_t i = 0; i < a.parts.size(); ++i) {
        if (!equal(*a.parts[i], *b.parts[i])) return false;
    }
    return true;
}

// Whether the value can be another number than a real one, if x is real. If the expression is not
// prepared, `values` says which names stand for such numbers.
bool can_be_complex(const Expression& e, const Values* values) {
    const auto is_complex = [values](std::string_view name) {
        return values != nullptr && values->complex.contains(name);
    };
    switch (e.kind) {
        case Kind::Complex:
            return true;
        case Kind::Variable:
            return is_complex(e.name);
        case Kind::Ans:
            return is_complex(kAns);
        case Kind::Special:
            if (e.special->id != SpecialId::Conjugate) return false;
            break;
        case Kind::Builtin:
            if (e.builtin->id == Builtin::Abs) return false;
            break;
        case Kind::Call:
            if (e.parts.size() == 1 && values != nullptr) {
                const auto f = values->functions.find(split_derivative_name(e.name).function);
                if (f != values->functions.end() && f->second.complex) return true;
            }
            break;
        default:
            break;
    }
    return std::ranges::any_of(
        e.parts, [values](const ExpressionPtr& part) { return can_be_complex(*part, values); });
}

bool is_e(const Expression& e) { return e.kind == Kind::Constant && e.builtin->id == Builtin::E; }

// ln(2) or sin(3): a function of a number. A textbook writes it after x: 2^x ln(2), x ln(10).
bool is_value_of_function(const Expression& e) { return e.kind == Kind::Builtin && !depends(e); }

// The order in which a textbook writes factors that change with x: x and its powers, then
// functions, then sums: 2x e^(-x^2), x^x (ln(x) + 1).
int rank(const Expression& e) {
    switch (e.kind) {
        case Kind::Parameter:
            return 0;
        case Kind::Power:
            return e.parts[0]->kind == Kind::Parameter && !depends(*e.parts[1]) ? 0 : 1;
        case Kind::Multiply:
            return std::max(rank(*e.parts[0]), rank(*e.parts[1]));
        case Kind::Negate:
            return rank(*e.parts[0]);
        case Kind::Add:
        case Kind::Subtract:
            return 2;
        default:
            return 1;
    }
}

// ---- Differentiation ----

class Deriver {
  public:
    Deriver(expr::AngleMode angle_mode, const Values* values, std::size_t max_parts)
        : angle_mode_(angle_mode), values_(values), parts_left_(max_parts) {}

    bool too_large() const { return too_large_; }

    ExpressionPtr d(const ExpressionPtr& pointer) {
        const Expression& e = *pointer;
        if (too_large_) return integer(0);
        switch (e.kind) {
            case Kind::Number:
            case Kind::Constant:
            case Kind::Ans:
            case Kind::Variable:
            case Kind::Column:
            case Kind::NamedList:
            case Kind::Complex:
            case Kind::Dots:
                return integer(0);
            case Kind::Parameter:
                return integer(1);
            case Kind::Negate:
                return neg(d(e.parts[0]));
            case Kind::Add:
                return add(d(e.parts[0]), d(e.parts[1]));
            case Kind::Subtract:
                return sub(d(e.parts[0]), d(e.parts[1]));
            case Kind::Multiply:
                return product_rule(e.parts[0], e.parts[1]);
            case Kind::Divide:
                return quotient_rule(e.parts[0], e.parts[1]);
            case Kind::Power:
                return power_rule(pointer);
            case Kind::Builtin:
                return builtin_rule(pointer);
            case Kind::Call:
                return chain_rule(e);
            case Kind::Special:
                return special_rule(pointer);
            case Kind::Derivative:  // (x^2)'' for (x^2)'
                return make({.kind = Kind::Derivative, .name = e.name + "'", .parts = e.parts});
            case Kind::Integral:  // its ends cannot use x
                return integer(0);
            case Kind::List:
                return list_rule(pointer);
            case Kind::Index:
                return depends(e) ? none_of(pointer) : integer(0);
        }
        return integer(0);  // not reached
    }

  private:
    // ---- The rules ----

    ExpressionPtr product_rule(const ExpressionPtr& u, const ExpressionPtr& v) {
        if (!depends(*u)) return mul(u, d(v));
        if (!depends(*v)) return mul(d(u), v);
        return add(mul(d(u), v), mul(u, d(v)));
    }

    ExpressionPtr quotient_rule(const ExpressionPtr& u, const ExpressionPtr& v) {
        if (!depends(*v)) return div(d(u), v);
        const ExpressionPtr square = pow(v, integer(2));
        if (!depends(*u)) return neg(div(mul(u, d(v)), square));
        return div(sub(mul(d(u), v), mul(u, d(v))), square);
    }

    ExpressionPtr power_rule(const ExpressionPtr& e) {
        const ExpressionPtr& base = e->parts[0];
        const ExpressionPtr& exponent = e->parts[1];
        const bool base_changes = depends(*base);
        const bool exponent_changes = depends(*exponent);
        if (!base_changes && !exponent_changes) return integer(0);
        if (!exponent_changes) {  // n·u^(n-1)·u'
            return mul(mul(exponent, pow(base, sub(exponent, integer(1)))), d(base));
        }
        const ExpressionPtr logarithm = is_e(*base) ? integer(1) : call(Builtin::Ln, {base});
        if (!base_changes) return mul(mul(e, logarithm), d(exponent));  // a^u·ln(a)·u'
        // u^v = e^(v ln u)
        return mul(e, add(mul(d(exponent), logarithm), div(mul(exponent, d(base)), base)));
    }

    ExpressionPtr builtin_rule(const ExpressionPtr& e) {
        const ExpressionPtr& u = e->parts[0];
        switch (e->builtin->id) {
            case Builtin::Sqrt:
                return div(d(u), mul(integer(2), e));
            case Builtin::Cbrt:
                return div(d(u), mul(integer(3), pow(e, integer(2))));
            case Builtin::Root: {
                const ExpressionPtr& n = e->parts[1];
                if (depends(*n)) return power_rule(make(Kind::Power, {u, div(integer(1), n)}));
                return div(mul(d(u), e), mul(n, u));  // u^(1/n) has the derivative u'·u^(1/n)/(n·u)
            }
            case Builtin::Abs:
                if (can_be_complex(*u, values_)) {  // |u|^2 is the sum of re(u)^2 and im(u)^2
                    return div(
                        part_of(SpecialId::RealPart, mul(part_of(SpecialId::Conjugate, u), d(u))),
                        e);
                }
                return div(mul(u, d(u)), e);
            case Builtin::Exp:
                return mul(e, d(u));
            case Builtin::Ln:
                return div(d(u), u);
            case Builtin::Log:
                return div(d(u), mul(u, call(Builtin::Ln, {integer(10)})));
            case Builtin::Sin:
                return mul(angle_factor(), mul(call(Builtin::Cos, {u}), d(u)));
            case Builtin::Cos:
                return neg(mul(angle_factor(), mul(call(Builtin::Sin, {u}), d(u))));
            case Builtin::Tan:
                return mul(angle_factor(), div(d(u), pow(call(Builtin::Cos, {u}), integer(2))));
            case Builtin::Asin:
                return mul(inverse_factor(), div(d(u), root_of_one_minus_square(u)));
            case Builtin::Acos:
                return neg(mul(inverse_factor(), div(d(u), root_of_one_minus_square(u))));
            case Builtin::Atan:
                return mul(inverse_factor(), div(d(u), add(integer(1), pow(u, integer(2)))));
            default:  // Pi, E and Ans are not functions
                return integer(0);
        }
    }

    // What has no derivative, as x!, or none that this knows, stays as it is with a ' behind it,
    // and has no value.
    ExpressionPtr none_of(const ExpressionPtr& e) {
        return make({.kind = Kind::Derivative, .name = "'", .parts = {e}});
    }

    // [x, x^2] has [1, 2x].
    ExpressionPtr list_rule(const ExpressionPtr& e) {
        if (!depends(*e)) return integer(0);
        if (std::ranges::contains(e->parts, Kind::Dots, &Expression::kind)) return none_of(e);
        std::vector<ExpressionPtr> parts;
        for (const ExpressionPtr& part : e->parts) parts.push_back(d(part));
        return make(Kind::List, std::move(parts));
    }

    // The sum of a list u has the sum of u' as its derivative; and if u' is only one number, that
    // times how many there are. For the mean it is that number itself.
    ExpressionPtr sum_rule(const ExpressionPtr& e) {
        std::vector<ExpressionPtr> parts;
        for (const ExpressionPtr& part : e->parts) parts.push_back(d(part));
        if (parts.size() > 1) return make_like(*e, std::move(parts));  // sum(x, 2, x^2)
        if (is_list(*parts[0], values_)) return make_like(*e, std::move(parts));
        if (e->special->id == SpecialId::Average) return parts[0];
        return mul(make({.kind = Kind::Special,
                         .special = &special(SpecialId::Count),
                         .parts = {list_in(e->parts[0])}}),
                   parts[0]);
    }
    // A list that is as long as this one: v for -2(v - x).
    ExpressionPtr list_in(const ExpressionPtr& e) const {
        if (e->kind == Kind::Index) return e;
        for (const ExpressionPtr& part : e->parts) {
            if (is_list(*part, values_)) return list_in(part);
            if (e->kind == Kind::Call) break;  // the other part of a prepared one is its function
        }
        return e;
    }
    ExpressionPtr make_like(const Expression& special, std::vector<ExpressionPtr> parts) {
        return make({.kind = Kind::Special, .special = special.special, .parts = std::move(parts)});
    }

    // The larger one of u and v is (u + v + |u - v|)/2, and the smaller one has a minus there.
    ExpressionPtr larger_rule(const ExpressionPtr& e) {
        const bool list = e->parts.size() == 1 && e->parts[0]->kind == Kind::List &&
                          !std::ranges::contains(e->parts[0]->parts, Kind::Dots, &Expression::kind);
        const std::vector<ExpressionPtr>& numbers = list ? e->parts[0]->parts : e->parts;
        if (numbers.size() == 1) return list ? d(numbers[0]) : none_of(e);
        ExpressionPtr all = numbers[0];
        for (std::size_t k = 1; k + 1 < numbers.size(); ++k) {
            all = make_like(*e, {all, numbers[k]});
        }
        const ExpressionPtr& u = all;
        const ExpressionPtr& v = numbers.back();
        const ExpressionPtr du = d(u);
        const ExpressionPtr dv = d(v);
        const ExpressionPtr apart = sub(u, v);
        const ExpressionPtr turns = div(mul(apart, sub(du, dv)), call(Builtin::Abs, {apart}));
        const ExpressionPtr both = add(du, dv);
        return div(e->special->id == SpecialId::Greatest ? add(both, turns) : sub(both, turns),
                   integer(2));
    }

    ExpressionPtr list_function_rule(const ExpressionPtr& e) {
        switch (e->special->id) {
            case SpecialId::Sum:
            case SpecialId::Average:
                // The second list, of how often each number is there, is no sum.
                return e->parts.size() == 2 && is_list(*e->parts[0], values_) ? none_of(e)
                                                                              : sum_rule(e);
            case SpecialId::Count:
                return integer(0);
            case SpecialId::Least:
            case SpecialId::Greatest:
                return larger_rule(e);
            default:
                return none_of(e);
        }
    }

    // How fast P(X < u) grows is how high the curve of X is at u.
    ExpressionPtr special_rule(const ExpressionPtr& e) {
        if (!depends(*e)) return integer(0);
        if (takes_list(e->special->id)) return list_function_rule(e);
        if (takes_complex(e->special->id)) {
            const ExpressionPtr& u = e->parts[0];
            if (e->special->id != SpecialId::Angle) return part_of(e->special->id, d(u));
            return mul(inverse_factor(), part_of(SpecialId::ImaginaryPart, div(d(u), u)));
        }
        const ExpressionPtr none = none_of(e);
        const auto kind = distribution_kind(*e);
        if (!kind || stats::is_discrete(*kind)) return none;
        const NumberParts numbers = number_parts(*e);
        for (std::size_t i = 0; i < numbers.count; ++i) {
            if (depends(*e->parts[numbers.first + i])) return none;
        }
        const auto grows = [&](std::size_t part) {
            const ExpressionPtr& u = e->parts[part];
            return depends(*u) ? mul(curve_at(*e, u), d(u)) : integer(0);
        };
        switch (e->special->id) {
            case SpecialId::Between:
            case SpecialId::Cumulative:
                return sub(grows(1), grows(0));
            case SpecialId::Exactly:
                return integer(0);
            case SpecialId::Inverse:
                return div(d(e->parts[0]), curve_at(*e, e));
            default:
                return mul(slope_of_curve(e, *kind), d(e->parts[0]));
        }
    }

    // conj(u), re(u) or im(u)
    ExpressionPtr part_of(SpecialId id, const ExpressionPtr& u) {
        if (exact(*u)) return id == SpecialId::ImaginaryPart ? integer(0) : u;
        if (id == SpecialId::RealPart && u->kind == Kind::Special &&
            u->special->id == SpecialId::Conjugate) {
            return part_of(id, u->parts[0]);
        }
        return make({.kind = Kind::Special, .special = &special(id), .parts = {u}});
    }

    // How high the curve of the distribution that `e` is about is at u: normalpdf(u, 100, 15).
    ExpressionPtr curve_at(const Expression& e, const ExpressionPtr& u) {
        const NumberParts numbers = number_parts(e);
        const stats::DistributionKind kind = *distribution_kind(e);
        std::vector<ExpressionPtr> parts{u};
        for (std::size_t i = 0; i < numbers.count; ++i) {
            parts.push_back(e.parts[numbers.first + i]);
        }
        if (kind == stats::DistributionKind::Normal && parts.size() == 3 && is_zero(*parts[1])) {
            const auto deviation = exact(*parts[2]);
            if (deviation && is_one(*deviation)) parts.resize(1);  // normalpdf(u) is of N(0, 1)
        }
        return make(
            {.kind = Kind::Special, .special = &density_function(kind), .parts = std::move(parts)});
    }

    // The slope of a curve such as normalpdf(x, 100, 15), for its x.
    ExpressionPtr slope_of_curve(const ExpressionPtr& e, stats::DistributionKind kind) {
        const ExpressionPtr& x = e->parts[0];
        const NumberParts numbers = number_parts(*e);
        const auto number = [&](std::size_t i) {
            return i < numbers.count ? e->parts[numbers.first + i]
                                     : integer(static_cast<std::int64_t>(i));  // N(0, 1)
        };
        const ExpressionPtr first = number(0);
        const ExpressionPtr second = number(1);
        const ExpressionPtr one = integer(1);
        const ExpressionPtr two = integer(2);
        switch (kind) {
            case stats::DistributionKind::Normal:
                return neg(mul(div(sub(x, first), pow(second, two)), e));
            case stats::DistributionKind::Student:
                return neg(mul(div(mul(add(first, one), x), add(first, pow(x, two))), e));
            case stats::DistributionKind::ChiSquared:
                return mul(sub(div(sub(first, two), mul(two, x)), div(one, two)), e);
            case stats::DistributionKind::Fisher: {
                const ExpressionPtr both =
                    div(mul(first, add(first, second)), mul(two, add(second, mul(first, x))));
                return mul(sub(div(sub(first, two), mul(two, x)), both), e);
            }
            case stats::DistributionKind::Exponential:
                return neg(mul(first, e));
            default:  // Uniform
                return integer(0);
        }
    }

    ExpressionPtr root_of_one_minus_square(const ExpressionPtr& u) {
        return call(Builtin::Sqrt, {sub(integer(1), pow(u, integer(2)))});
    }

    // In degrees, sin(x) is the sine of the angle πx/180, whose derivative is π/180.
    ExpressionPtr angle_factor() {
        if (angle_mode_ == expr::AngleMode::Radians) return integer(1);
        return div(pi(), integer(180));
    }
    // ... and asin(x) is an angle in degrees: 180/π of the angle in radians.
    ExpressionPtr inverse_factor() {
        if (angle_mode_ == expr::AngleMode::Radians) return integer(1);
        return div(integer(180), pi());
    }

    // f(u) has the derivative f'(u)·u'. A prepared call carries the expression of f, so the call
    // of f' carries that of f'.
    ExpressionPtr chain_rule(const Expression& e) {
        Expression derived{.kind = Kind::Call, .name = e.name + "'", .parts = {e.parts[0]}};
        if (e.parts.size() == 2) derived.parts.push_back(derivative_of_function(e.parts[1]));
        return mul(make(std::move(derived)), d(e.parts[0]));
    }

    // Each function once, however often it is called.
    ExpressionPtr derivative_of_function(const ExpressionPtr& function) {
        const auto found = functions_.find(function.get());
        if (found != functions_.end()) return found->second;
        ExpressionPtr result = d(function);
        functions_.emplace(function.get(), result);
        return result;
    }

    // ---- Making parts, as simply as a textbook writes them ----

    ExpressionPtr make(Expression expression) {
        if (parts_left_ == 0) {
            too_large_ = true;
        } else {
            --parts_left_;
        }
        return std::make_shared<const Expression>(std::move(expression));
    }

    ExpressionPtr make(Kind kind, std::vector<ExpressionPtr> parts) {
        return make(Expression{.kind = kind, .parts = std::move(parts)});
    }

    ExpressionPtr call(Builtin id, std::vector<ExpressionPtr> arguments) {
        return make(
            Expression{.kind = Kind::Builtin, .builtin = info(id), .parts = std::move(arguments)});
    }

    ExpressionPtr pi() {
        const expr::BuiltinInfo* constant = info(Builtin::Pi);
        return make(
            Expression{.kind = Kind::Constant, .value = constant->value, .builtin = constant});
    }

    ExpressionPtr written(std::string digits, double value) {
        return make(Expression{.kind = Kind::Number, .value = value, .name = std::move(digits)});
    }

    ExpressionPtr integer(std::int64_t value) { return number(Rational{value, 1, false}); }

    ExpressionPtr number(const Rational& r) {
        if (r.above < 0) return make(Kind::Negate, {number(negated(r))});
        if (r.below == 1) return written(std::to_string(r.above), static_cast<double>(r.above));
        const double value = static_cast<double>(r.above) / static_cast<double>(r.below);
        if (r.decimal) {
            if (auto digits = decimal_digits(r.above, r.below)) return written(*digits, value);
            return written(expr::format_for_display(value), value);
        }
        return make(Kind::Divide, {integer(r.above), integer(r.below)});
    }

    ExpressionPtr add(const ExpressionPtr& a, const ExpressionPtr& b) { return sum(a, b, false); }
    ExpressionPtr sub(const ExpressionPtr& a, const ExpressionPtr& b) { return sum(a, b, true); }

    ExpressionPtr sum(const ExpressionPtr& a, const ExpressionPtr& b, bool subtract) {
        if (is_zero(*b)) return a;
        if (is_zero(*a)) return subtract ? neg(b) : b;
        std::vector<Term> terms;
        add_terms(a, false, terms);
        add_terms(b, subtract, terms);
        if (auto collected = collect(terms)) return *collected;
        return make(subtract ? Kind::Subtract : Kind::Add, {a, b});
    }

    ExpressionPtr neg(const ExpressionPtr& a) {
        if (const auto value = exact(*a)) return number(negated(*value));
        if (a->kind == Kind::Negate) return a->parts[0];
        if (a->kind == Kind::Add || a->kind == Kind::Subtract) {
            std::vector<Term> terms;
            add_terms(a, true, terms);
            if (auto collected = collect(terms)) return *collected;
        }
        return make(Kind::Negate, {a});
    }

    // Numbers first, then what does not change with x: 2x, a cos(ax). x·x^2 is x^3, and a number
    // times a fraction goes above its line.
    ExpressionPtr mul(const ExpressionPtr& a, const ExpressionPtr& b) {
        const auto ra = exact(*a);
        const auto rb = exact(*b);
        if (ra && rb) {
            if (const auto p = product(*ra, *rb)) return number(*p);
        }
        if ((ra && ra->above == 0) || (rb && rb->above == 0)) return integer(0);
        if (ra && is_one(*ra)) return b;
        if (rb && is_one(*rb)) return a;
        if (a->kind == Kind::Negate) return neg(mul(a->parts[0], b));
        if (b->kind == Kind::Negate) return neg(mul(a, b->parts[0]));
        if (rb && !ra) return mul(b, a);
        if (ra) {
            if (b->kind == Kind::Divide) return div(mul(a, b->parts[0]), b->parts[1]);
            if (b->kind == Kind::Multiply) {
                if (const auto first = exact(*b->parts[0])) {
                    if (const auto p = product(*ra, *first)) return mul(number(*p), b->parts[1]);
                }
            }
            return make(Kind::Multiply, {a, b});
        }
        if (b->kind == Kind::Multiply && exact(*b->parts[0])) {
            return mul(b->parts[0], mul(a, b->parts[1]));
        }
        if (a->kind == Kind::Multiply && exact(*a->parts[0])) {
            return mul(a->parts[0], mul(a->parts[1], b));
        }
        if (b->kind == Kind::Divide) return div(mul(a, b->parts[0]), b->parts[1]);
        if (a->kind == Kind::Divide) return div(mul(a->parts[0], b), a->parts[1]);
        if (auto merged = same_base(a, b)) return *merged;
        if (a->kind == Kind::Multiply) {  // x sin(x) · sin(x) is x sin²(x)
            if (auto merged = same_base(a->parts[1], b)) return mul(a->parts[0], *merged);
        }
        if (b->kind == Kind::Multiply) {
            if (auto merged = same_base(a, b->parts[0])) return mul(*merged, b->parts[1]);
        }
        const bool a_changes = depends(*a);
        const bool b_changes = depends(*b);
        if (a_changes && !b_changes && !is_value_of_function(*b)) {
            return make(Kind::Multiply, {b, a});
        }
        if (a_changes && b_changes && rank(*b) < rank(*a)) return make(Kind::Multiply, {b, a});
        return make(Kind::Multiply, {a, b});
    }

    ExpressionPtr div(const ExpressionPtr& a, const ExpressionPtr& b) {
        const auto ra = exact(*a);
        const auto rb = exact(*b);
        if (ra && rb) {
            if (const auto q = quotient(*ra, *rb)) return number(*q);
        }
        if (ra && ra->above == 0) return integer(0);
        if (rb && is_one(*rb)) return a;
        if (equal(*a, *b)) return integer(1);
        if (a->kind == Kind::Negate) return neg(div(a->parts[0], b));
        if (b->kind == Kind::Negate) return neg(div(a, b->parts[0]));
        if (a->kind == Kind::Divide) return div(a->parts[0], mul(a->parts[1], b));
        if (b->kind == Kind::Divide) return div(mul(a, b->parts[1]), b->parts[0]);
        if (auto reduced = reduce(a, b)) return *reduced;
        return make(Kind::Divide, {a, b});
    }

    // 2x/(2√u) is x/√u, and 3/(6x) is 1/(2x).
    std::optional<ExpressionPtr> reduce(const ExpressionPtr& a, const ExpressionPtr& b) {
        const auto [above, above_rest] = coefficient(a);
        const auto [below, below_rest] = coefficient(b);
        if (is_one(above) && is_one(below)) return std::nullopt;
        if (above.decimal || below.decimal) return std::nullopt;  // 2x/3.3 stays as it is typed
        const auto ratio = quotient(above, below);
        if (!ratio || (ratio->above == above.above && ratio->below == below.above)) {
            return std::nullopt;  // nothing to take out
        }
        const ExpressionPtr top = times_rest(ratio->above, above_rest);
        const ExpressionPtr bottom = times_rest(ratio->below, below_rest);
        if (!below_rest && ratio->below == 1) return top;
        return make(Kind::Divide, {top, bottom});
    }

    // 3x is 3 and x; 3 is 3 and nothing; x is 1 and x.
    static std::pair<Rational, ExpressionPtr> coefficient(const ExpressionPtr& e) {
        if (const auto value = exact(*e)) return {*value, nullptr};
        if (e->kind == Kind::Multiply) {
            if (const auto first = exact(*e->parts[0])) return {*first, e->parts[1]};
        }
        return {Rational{1, 1, false}, e};
    }

    ExpressionPtr times_rest(std::int64_t factor, const ExpressionPtr& rest) {
        if (!rest) return integer(factor);
        return mul(integer(factor), rest);
    }

    // x·x^2 is x^3, if both powers are whole numbers.
    std::optional<ExpressionPtr> same_base(const ExpressionPtr& a, const ExpressionPtr& b) {
        const ExpressionPtr& base = a->kind == Kind::Power ? a->parts[0] : a;
        const ExpressionPtr& other = b->kind == Kind::Power ? b->parts[0] : b;
        if (!equal(*base, *other)) return std::nullopt;
        const auto first = a->kind == Kind::Power ? exact(*a->parts[1]) : Rational{1, 1, false};
        const auto second = b->kind == Kind::Power ? exact(*b->parts[1]) : Rational{1, 1, false};
        if (!first || !second || first->below != 1 || second->below != 1) return std::nullopt;
        const auto total = plus(*first, *second);
        if (!total) return std::nullopt;
        return pow(base, number(*total));
    }

    ExpressionPtr pow(const ExpressionPtr& a, const ExpressionPtr& b) {
        const auto rb = exact(*b);
        if (rb && rb->above == 0) return integer(1);
        if (rb && is_one(*rb)) return a;
        const auto ra = exact(*a);
        if (ra && rb && rb->below == 1 && rb->above >= -64 && rb->above <= 64) {
            if (const auto p = power(*ra, rb->above)) return number(*p);
        }
        if (ra && is_one(*ra)) return a;
        if (a->kind == Kind::Power && rb && rb->below == 1) {  // (x^2)^3 is x^6
            if (const auto inner = exact(*a->parts[1])) {
                if (const auto p = product(*inner, *rb)) return pow(a->parts[0], number(*p));
            }
        }
        return make(Kind::Power, {a, b});
    }

    // ---- Sums: like terms are added up ----

    struct Term {
        Rational coefficient;
        ExpressionPtr rest;  // nullptr for a number alone
    };

    // 3x^2 - a + 1 is 3·x^2, -1·a and 1.
    static void add_terms(const ExpressionPtr& e, bool minus, std::vector<Term>& terms) {
        if (const auto value = exact(*e)) {
            terms.push_back({minus ? negated(*value) : *value, nullptr});
            return;
        }
        switch (e->kind) {
            case Kind::Add:
            case Kind::Subtract:
                add_terms(e->parts[0], minus, terms);
                add_terms(e->parts[1], e->kind == Kind::Subtract ? !minus : minus, terms);
                return;
            case Kind::Negate:
                add_terms(e->parts[0], !minus, terms);
                return;
            case Kind::Multiply:
                if (const auto first = exact(*e->parts[0])) {
                    terms.push_back({minus ? negated(*first) : *first, e->parts[1]});
                    return;
                }
                break;
            default:
                break;
        }
        terms.push_back({Rational{minus ? -1 : 1, 1, false}, e});
    }

    // The terms with the same rest added up, in the order they come, with the number last:
    // x^2 + 1 - 2x^2 is -x^2 + 1. Nothing if a sum would be too large.
    std::optional<ExpressionPtr> collect(const std::vector<Term>& terms) {
        std::vector<Term> merged;
        Rational number_alone{0, 1, false};
        for (const Term& term : terms) {
            Rational* total = &number_alone;
            if (term.rest) {
                const auto same = std::ranges::find_if(
                    merged, [&term](const Term& other) { return equal(*other.rest, *term.rest); });
                if (same == merged.end()) {
                    merged.push_back(term);
                    continue;
                }
                total = &same->coefficient;
            }
            const auto added = plus(*total, term.coefficient);
            if (!added) return std::nullopt;
            *total = *added;
        }
        std::erase_if(merged, [](const Term& term) { return term.coefficient.above == 0; });
        if (number_alone.above != 0) merged.push_back({number_alone, nullptr});
        if (merged.empty()) return integer(0);
        // 1 - x^2 rather than -x^2 + 1: a sum starts with a term that is added, if it has one.
        const auto added = std::ranges::find_if(
            merged, [](const Term& term) { return term.coefficient.above > 0; });
        if (added != merged.end()) std::rotate(merged.begin(), added, added + 1);
        ExpressionPtr result = term_expression(merged.front());
        for (std::size_t i = 1; i < merged.size(); ++i) {
            const bool minus = merged[i].coefficient.above < 0;
            const Term term{minus ? negated(merged[i].coefficient) : merged[i].coefficient,
                            merged[i].rest};
            result = make(minus ? Kind::Subtract : Kind::Add, {result, term_expression(term)});
        }
        return result;
    }

    ExpressionPtr term_expression(const Term& term) {
        if (!term.rest) return number(term.coefficient);
        if (term.coefficient.above < 0) {
            return neg(term_expression({negated(term.coefficient), term.rest}));
        }
        if (is_one(term.coefficient)) return term.rest;
        return mul(number(term.coefficient), term.rest);
    }

    expr::AngleMode angle_mode_;
    const Values* values_;
    std::size_t parts_left_;
    bool too_large_ = false;
    std::map<const Expression*, ExpressionPtr> functions_;
};

// ---- Where a function has no value ----

// Finds the parts of a prepared function that have no value for some x, such as ln(x), √x and
// 1/(x - 1): the function has none there either. A sum or a product has one where its parts do.
class Gaps {
  public:
    explicit Gaps(expr::AngleMode angle_mode) : angle_mode_(angle_mode) {}

    std::vector<ExpressionPtr> parts_of(const ExpressionPtr& function) {
        look(function);
        return std::move(parts_);
    }

  private:
    void look(const ExpressionPtr& pointer) {
        const Expression& e = *pointer;
        switch (e.kind) {
            case Kind::Number:
            case Kind::Constant:
            case Kind::Ans:
            case Kind::Variable:
            case Kind::Parameter:
            case Kind::Complex:
            case Kind::Integral:
                return;
            case Kind::Divide: {
                look(e.parts[0]);
                const auto one =
                    std::make_shared<const Expression>(Expression{.value = 1, .name = "1"});
                return add(std::make_shared<const Expression>(
                    Expression{.kind = Kind::Divide, .parts = {one, e.parts[1]}}));
            }
            case Kind::Power: {
                const auto exponent = number(e.parts[1]);
                if (exponent && *exponent >= 1 && std::trunc(*exponent) == *exponent) {
                    return look(e.parts[0]);  // x^3
                }
                const auto base = number(e.parts[0]);
                if (base && *base > 0) return look(e.parts[1]);  // 2^x
                return add(pointer);
            }
            case Kind::Builtin:
                switch (e.builtin->id) {
                    case Builtin::Sqrt:
                    case Builtin::Root:
                    case Builtin::Ln:
                    case Builtin::Log:
                    case Builtin::Tan:
                    case Builtin::Asin:
                    case Builtin::Acos:
                        return add(pointer);
                    default:
                        return look(e.parts[0]);
                }
            case Kind::Special:
                switch (e.special->id) {
                    case SpecialId::Between:
                    case SpecialId::Exactly:
                    case SpecialId::Cumulative:
                    case SpecialId::Least:
                    case SpecialId::Greatest:
                    case SpecialId::Conjugate:
                    case SpecialId::RealPart:
                    case SpecialId::ImaginaryPart:
                        for (const ExpressionPtr& part : e.parts) look(part);
                        return;
                    default:
                        return add(pointer);
                }
            case Kind::Call: {
                const std::vector<ExpressionPtr> inside = Gaps(angle_mode_).parts_of(e.parts[1]);
                if (inside.empty()) return look(e.parts[0]);
                for (const ExpressionPtr& part : inside) {  // the same call, of that part alone
                    Expression call = e;
                    call.parts[1] = part;
                    add(std::make_shared<const Expression>(std::move(call)));
                }
                return;
            }
            default:
                for (const ExpressionPtr& part : e.parts) look(part);
        }
    }

    void add(const ExpressionPtr& part) {
        const bool known = std::ranges::any_of(
            parts_, [&part](const ExpressionPtr& other) { return equal(*other, *part); });
        if (!known && !number(part)) parts_.push_back(part);
    }

    // The value of a part that does not change with x, if it has one.
    std::optional<double> number(const ExpressionPtr& part) const {
        if (depends(*part)) return std::nullopt;
        const auto value = evaluate(measure(part), angle_mode_);
        if (!value) return std::nullopt;
        return *value;
    }

    expr::AngleMode angle_mode_;
    std::vector<ExpressionPtr> parts_;
};

// Whether `part` has to be calculated for `e`.
bool uses(const Expression& e, const Expression& part) {
    if (equal(e, part)) return true;
    if (e.kind == Kind::Call) return uses(*e.parts[0], part);  // the x of its function is its own
    return std::ranges::any_of(e.parts,
                               [&part](const ExpressionPtr& inner) { return uses(*inner, part); });
}

// ---- Text ----

int precedence(const Expression& e) {
    if (degrees_of(e) != nullptr) return 5;  // 30°
    switch (e.kind) {
        case Kind::Add:
        case Kind::Subtract:
            return 1;
        case Kind::Multiply:
        case Kind::Divide:
            return 2;
        case Kind::Negate:
            return 3;
        case Kind::Power:
            return 4;
        default:
            return 5;
    }
}

std::string wrapped(const Expression& e, bool needed) {
    std::string text = input_text(e);
    return needed ? "(" + text + ")" : text;
}

bool starts_with_digit(const std::string& text) {
    return !text.empty() && ((text[0] >= '0' && text[0] <= '9') || text[0] == '.');
}

}  // namespace

DerivativeName split_derivative_name(std::string_view name) {
    const std::size_t end = name.find('\'');
    if (end == std::string_view::npos) return {name, 0};
    return {name.substr(0, end), name.size() - end};
}

std::optional<ExpressionPtr> derivative(const ExpressionPtr& expression, expr::AngleMode angle_mode,
                                        const Values* values, std::size_t max_parts) {
    Deriver deriver(angle_mode, values, max_parts);
    ExpressionPtr result = deriver.d(expression);
    if (deriver.too_large()) return std::nullopt;
    return result;
}

std::optional<ExpressionPtr> derivative_in_domain(const ExpressionPtr& expression,
                                                  expr::AngleMode angle_mode) {
    const std::optional<ExpressionPtr> slope = derivative(expression, angle_mode);
    // One that takes too long to calculate, as the caller will say, also takes long to look
    // through.
    if (!slope || measure(*slope).steps > kMaxSteps) return slope;
    const auto zero = std::make_shared<const Expression>(Expression{.name = "0"});
    ExpressionPtr result = *slope;
    for (const ExpressionPtr& part : Gaps(angle_mode).parts_of(expression)) {
        if (uses(**slope, *part)) continue;
        const auto nothing = std::make_shared<const Expression>(
            Expression{.kind = Kind::Multiply, .parts = {zero, part}});
        result = std::make_shared<const Expression>(
            Expression{.kind = Kind::Add, .parts = {nothing, result}});
    }
    // A formula of thousands of numbers and signs keeps the derivative that it can have.
    const Prepared whole = measure(result);
    return whole.steps <= kMaxSteps && whole.depth <= kMaxDepth ? result : slope;
}

bool has_derivative(const Expression& e) {
    return e.kind == Kind::Derivative ||
           std::ranges::any_of(e.parts,
                               [](const ExpressionPtr& part) { return has_derivative(*part); });
}

ExpressionPtr with_parameter(const ExpressionPtr& expression, std::string_view parameter) {
    if (expression->kind == Kind::Parameter) {
        if (expression->name == parameter) return expression;
        return std::make_shared<const Expression>(
            Expression{.kind = Kind::Parameter, .name = std::string(parameter)});
    }
    Expression copy = *expression;
    // A prepared call carries its function, whose parameter is its own, and the x of what an
    // integral integrates is its own too.
    const std::size_t first = copy.kind == Kind::Integral ? 1 : 0;
    const std::size_t count = copy.kind == Kind::Call ? 1 : copy.parts.size();
    for (std::size_t i = first; i < count; ++i)
        copy.parts[i] = with_parameter(copy.parts[i], parameter);
    return std::make_shared<const Expression>(std::move(copy));
}

std::string input_text(const Expression& e) {
    if (const Expression* const angle = degrees_of(e)) {
        return wrapped(*angle, precedence(*angle) < 5) + "°";
    }
    switch (e.kind) {
        case Kind::Number:
            return e.name;
        case Kind::Constant:
            return std::string(e.builtin->name);
        case Kind::Ans:
            return "Ans";
        case Kind::Variable:
        case Kind::Parameter:
        case Kind::Column:
        case Kind::NamedList:
        case Kind::Complex:
            return e.name;
        case Kind::List:
            return list_text(e, input_text);
        case Kind::Dots:
            return "...";
        case Kind::Index:
            return wrapped(*e.parts[0], precedence(*e.parts[0]) < 5) + index_text(e, input_text);
        case Kind::Call:
            return (is_curve_of_y(e.name) ? shown_function(e.name) : e.name) + "(" +
                   input_text(*e.parts[0]) + ")";
        case Kind::Derivative:
            return "(" + input_text(*e.parts[0]) + ")" + e.name;
        case Kind::Builtin: {
            if (e.builtin->id == Builtin::Abs) return "|" + input_text(*e.parts[0]) + "|";
            std::string text = std::string(e.builtin->name) + "(";
            for (std::size_t i = 0; i < e.parts.size(); ++i) {
                if (i > 0) text += ", ";
                text += input_text(*e.parts[i]);
            }
            return text + ")";
        }
        case Kind::Negate: {
            const Expression& inside = *e.parts[0];
            return "-" + wrapped(inside, precedence(inside) < 2 || inside.kind == Kind::Negate);
        }
        case Kind::Add:
        case Kind::Subtract: {
            const Expression& right = *e.parts[1];
            const bool wrap =
                right.kind == Kind::Negate || (e.kind == Kind::Subtract && precedence(right) == 1);
            return input_text(*e.parts[0]) + (e.kind == Kind::Add ? " + " : " - ") +
                   wrapped(right, wrap);
        }
        case Kind::Multiply: {
            const Expression& left = *e.parts[0];
            const Expression& right = *e.parts[1];
            const std::string before = wrapped(left, precedence(left) < 2);
            const std::string after =
                wrapped(right, precedence(right) < 2 || right.kind == Kind::Negate);
            const bool call = before.ends_with('\'') && after.starts_with('(');  // (x^2)' (x + 1)
            if (starts_with_digit(after) || call) return before + "*" + after;
            return before + (left.kind == Kind::Number ? "" : " ") + after;
        }
        case Kind::Divide: {
            const Expression& below = *e.parts[1];
            return wrapped(*e.parts[0], precedence(*e.parts[0]) < 2) + "/" +
                   wrapped(below, precedence(below) <= 3);
        }
        case Kind::Power: {
            const Expression& base = *e.parts[0];
            const Expression& exponent = *e.parts[1];
            return wrapped(base, precedence(base) <= 4) + "^" +
                   wrapped(exponent, precedence(exponent) < 5);
        }
        case Kind::Special:
            if (e.special->id == SpecialId::Factorial) {
                return wrapped(*e.parts[0],
                               precedence(*e.parts[0]) < 5 || e.parts[0]->kind == Kind::Special) +
                       "!";
            }
            return special_text(e, input_text);
        case Kind::Integral:  // ∫(x^2, 0, 1), or ∫(4.9t^2 dt, 0, 2)
            return "∫(" + input_text(*e.parts[0]) + (e.name == "x" ? "" : " d" + e.name) + ", " +
                   input_text(*e.parts[1]) + ", " + input_text(*e.parts[2]) + ")";
    }
    return {};  // not reached
}

}  // namespace calc::sheet
