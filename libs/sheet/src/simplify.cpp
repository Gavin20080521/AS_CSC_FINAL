#include "simplify.hpp"

#include <algorithm>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "calc/expr/builtins.hpp"
#include "calc/expr/display.hpp"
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

}  // namespace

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
        case Kind::NamedMatrix:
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

bool is_e(const Expression& e) { return e.kind == Kind::Constant && e.builtin->id == Builtin::E; }

ExpressionPtr Simplifier::make(Expression expression) {
    if (parts_left_ == 0) {
        too_large_ = true;
    } else {
        --parts_left_;
    }
    return std::make_shared<const Expression>(std::move(expression));
}

ExpressionPtr Simplifier::make(Kind kind, std::vector<ExpressionPtr> parts) {
    return make(Expression{.kind = kind, .parts = std::move(parts)});
}

ExpressionPtr Simplifier::call(Builtin id, std::vector<ExpressionPtr> arguments) {
    return make(
        Expression{.kind = Kind::Builtin, .builtin = info(id), .parts = std::move(arguments)});
}

ExpressionPtr Simplifier::pi() {
    const expr::BuiltinInfo* constant = info(Builtin::Pi);
    return make(Expression{.kind = Kind::Constant, .value = constant->value, .builtin = constant});
}

ExpressionPtr Simplifier::written(std::string digits, double value) {
    return make(Expression{.kind = Kind::Number, .value = value, .name = std::move(digits)});
}

ExpressionPtr Simplifier::integer(std::int64_t value) { return number(Rational{value, 1, false}); }

ExpressionPtr Simplifier::number(const Rational& r) {
    if (r.above < 0) return make(Kind::Negate, {number(negated(r))});
    if (r.below == 1) return written(std::to_string(r.above), static_cast<double>(r.above));
    const double value = static_cast<double>(r.above) / static_cast<double>(r.below);
    if (r.decimal) {
        if (auto digits = decimal_digits(r.above, r.below)) return written(*digits, value);
        return written(expr::format_for_display(value), value);
    }
    return make(Kind::Divide, {integer(r.above), integer(r.below)});
}

ExpressionPtr Simplifier::add(const ExpressionPtr& a, const ExpressionPtr& b) {
    return sum(a, b, false);
}
ExpressionPtr Simplifier::sub(const ExpressionPtr& a, const ExpressionPtr& b) {
    return sum(a, b, true);
}

ExpressionPtr Simplifier::sum(const ExpressionPtr& a, const ExpressionPtr& b, bool subtract) {
    if (is_zero(*b)) return a;
    if (is_zero(*a)) return subtract ? neg(b) : b;
    std::vector<Term> terms;
    add_terms(a, false, terms);
    add_terms(b, subtract, terms);
    if (auto collected = collect(terms)) return *collected;
    return make(subtract ? Kind::Subtract : Kind::Add, {a, b});
}

ExpressionPtr Simplifier::neg(const ExpressionPtr& a) {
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
ExpressionPtr Simplifier::mul(const ExpressionPtr& a, const ExpressionPtr& b) {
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

ExpressionPtr Simplifier::div(const ExpressionPtr& a, const ExpressionPtr& b) {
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
std::optional<ExpressionPtr> Simplifier::reduce(const ExpressionPtr& a, const ExpressionPtr& b) {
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
std::pair<Rational, ExpressionPtr> Simplifier::coefficient(const ExpressionPtr& e) {
    if (const auto value = exact(*e)) return {*value, nullptr};
    if (e->kind == Kind::Multiply) {
        if (const auto first = exact(*e->parts[0])) return {*first, e->parts[1]};
    }
    return {Rational{1, 1, false}, e};
}

ExpressionPtr Simplifier::times_rest(std::int64_t factor, const ExpressionPtr& rest) {
    if (!rest) return integer(factor);
    return mul(integer(factor), rest);
}

// x·x^2 is x^3, if both powers are whole numbers.
std::optional<ExpressionPtr> Simplifier::same_base(const ExpressionPtr& a, const ExpressionPtr& b) {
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

ExpressionPtr Simplifier::pow(const ExpressionPtr& a, const ExpressionPtr& b) {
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

// 3x^2 - a + 1 is 3·x^2, -1·a and 1.
void Simplifier::add_terms(const ExpressionPtr& e, bool minus, std::vector<Term>& terms) {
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
std::optional<ExpressionPtr> Simplifier::collect(const std::vector<Term>& terms) {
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
    const auto added =
        std::ranges::find_if(merged, [](const Term& term) { return term.coefficient.above > 0; });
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

ExpressionPtr Simplifier::term_expression(const Term& term) {
    if (!term.rest) return number(term.coefficient);
    if (term.coefficient.above < 0) {
        return neg(term_expression({negated(term.coefficient), term.rest}));
    }
    if (is_one(term.coefficient)) return term.rest;
    return mul(number(term.coefficient), term.rest);
}

}  // namespace calc::sheet
